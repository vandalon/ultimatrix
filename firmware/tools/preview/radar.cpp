// Renders the Radar face with the real drawing code and made-up aircraft.
// Usage: radar <output folder> [gif]; writes one PPM per scene and scenes.tsv (file, caption); with "gif" numbered frames (32 ms) instead.
#include <Arduino.h>
#include <algorithm>
#include <vector>
#include <fstream>
#include <math.h>
#include <string>
#include "RadarRenderer.h"
#include <FaceKit.h>

unsigned long millis() { return 0; }
namespace ezt { time_t fakeNow = 0; }
void (*onFlip)(MatrixPanel_I2S_DMA *) = nullptr;

static MatrixPanel_I2S_DMA display;
static std::string outDir;
static std::ofstream scenes;
static int sceneNumber = 0;

static void writePpm(const std::string &path) {
  FILE *f = fopen(path.c_str(), "wb");
  if (!f) { perror(path.c_str()); exit(1); }
  fprintf(f, "P6\n64 %d\n255\n", layout::height);
  for (int y = 0; y < layout::height; y++)
    for (int x = 0; x < 64; x++) {
      uint16_t c = display.getPixel(x, y);
      unsigned char rgb[] = {(unsigned char)((c >> 11) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
      fwrite(rgb, 1, sizeof(rgb), f);
    }
  fclose(f);
}

static void capture(const char *caption) {
  char name[32];
  snprintf(name, sizeof(name), "scene-%02d.ppm", sceneNumber++);
  writePpm(outDir + "/" + name);
  scenes << name << '\t' << caption << '\n';
}

// A plane at a distance and bearing from the clock, flying on a track
static radar::Plane plane(const char *hex, const char *flight, const char *type, float km, float bearing, float track, int knots, int32_t altitude) {
  radar::Plane p;
  const float b = bearing * M_PI / 180, t = track * M_PI / 180, v = knots * radar::kKnotKmh / 3600.0f;
  p.x = km * sinf(b); p.y = km * cosf(b);
  p.vx = v * sinf(t); p.vy = v * cosf(t);
  p.altitude = altitude; p.knots = knots;
  strlcpy(p.hex, hex, sizeof(p.hex)); strlcpy(p.flight, flight, sizeof(p.flight)); strlcpy(p.type, type, sizeof(p.type));
  return p;
}

static std::vector<radar::Plane> busySky() {
  return {
    plane("484444", "KLM677", "A332", 11, 205, 250, 237, 2525),
    plane("3c6444", "DLH954", "A320", 7, 40, 95, 424, 32000),
    plane("4ca2b0", "RYR3JL", "B738", 17, 300, 130, 440, 38000),
    plane("4b1815", "SWR1234", "A21N", 14, 100, 270, 380, 14500),
    plane("406a5d", "BAW4PK", "A319", 5, 160, 20, 250, 6200),
    plane("48ae10", "TRA6551", "B738", 9, 250, 70, 300, 9000),
    plane("a1b2c3", "N172SP", "C172", 19, 12, 190, 95, 3500),
    plane("45ac4d", "SAS1447", "A320", 22, 70, 250, 410, 34000),
    plane("471f01", "WZZ4492", "A321", 16, 340, 160, 360, 21000),
    plane("3e1234", "EZY88AB", "A320", 24, 200, 20, 330, 25000),
    plane("4840d6", "KLM1234", "E190", 3, 280, 90, 155, 1800),
    plane("484abc", "TUI44K", "B38M", 12, 130, 310, 400, 41000),
    plane("485fff", "MWAFA", "GLF5", 21, 235, 55, 0, radar::kGround),
    plane("c0ffee", "", "", 8, 5, 0, 0, radar::kNoAltitude),
  };
}

static void render(const std::vector<radar::Plane> &planes, float rangeKm, uint32_t now, float age, int selected, const std::vector<radarview::Marker> &markers, int speedUnit = 0) {
  radarview::Scene s;
  s.crispRings = getenv("PREVIEW_DIM") != nullptr;
  s.planes = planes.data(); s.count = planes.size(); s.age = age; s.rangeKm = rangeKm; s.scaleKm = (int)rangeKm; s.now = now; s.selected = selected;
  s.markers = markers.data(); s.markerCount = markers.size(); s.hour = 21; s.minute = 34; s.speedUnit = speedUnit;
  radarview::draw(display, s);
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: radar <folder> [gif]\n"); return 2; }
  outDir = argv[1];
  scenes.open(outDir + "/scenes.tsv");
  std::vector<radarview::Marker> near = {{"AMS", -9, 5}, {"RTM", 12.5f, -9}, {"LEY", 17.5f, 6}, {"HLM", -18, 12}};
  const auto sky = busySky();

  if (argc > 2 && std::string(argv[2]) == "gif") {   // the plane after plane round, 12 s
    std::vector<int> order;
    for (int i = 0; i < (int)sky.size(); i++) if (radarview::inScope(sky[i].x, sky[i].y, 20)) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return sky[a].x * sky[a].x + sky[a].y * sky[a].y < sky[b].x * sky[b].x + sky[b].y * sky[b].y; });
    std::ofstream timing(outDir + "/frames.tsv");
    for (int f = 0; f < 12000 / 50; f++) {
      const uint32_t t = f * 50;
      render(sky, 20, t, t / 1000.0f, order[(t / radarview::kSelectMs) % order.size()], near);
      char name[48];
      snprintf(name, sizeof(name), "/frame-%04d.ppm", f);
      writePpm(outDir + name);
      timing << (name + 1) << '\t' << t << '\n';
    }
    timing << "end\t" << 12000 << '\n';
    return 0;
  }

  if (argc > 2 && std::string(argv[2]) == "post") {   // true airport positions (home near Hilversum): AMS and LEY are 55 km apart, so scale 60 km
    auto wide = sky;
    std::vector<radar::Plane> few;
    for (auto &p : wide) { p.x *= 2.5f; p.y *= 2.5f; if (p.altitude != radar::kGround && p.altitude != radar::kNoAltitude && radarview::inScope(p.x, p.y, 58) && few.size() < 9) few.push_back(p); }
    render(few, 60, 900, 2, 2, {{"AMS", -28, 12}, {"LEY", 25, 28}, {"RTM", -50, -28}, {"UTC", -8, -17}});
    writePpm(outDir + "/post.ppm");
    return 0;
  }
  render(sky, 20, 500, 0, 1, near);                 capture("Busy sky, sweep in the north-east, the nearest planes in turn");
  render(sky, 20, 1700, 3, 4, near);                capture("Sweep in the south-east, another plane chosen");
  render(sky, 20, 2900, 6, 12, near);               capture("A plane on the ground (GND, grey)");
  render(sky, 20, 3300, 9, 3, near);                capture("Sweep in the north-west");
  render(sky, 20, 1200, 0, 5, near);                capture("Plane near the edge, airport labels");
  render(sky, 50, 900, 2, 7, {{"AMS", -9, 5}, {"RTM", 12.5f, -9}, {"LEY", 17.5f, 6}, {"HLM", -18, 12}, {"UTC", 30, 40}, {"EIN", 70 * 0.4f, -26}}); capture("Scale 50 km");
  render(sky, 15, 2200, 4, 4, near);                capture("Scale 15 km, the smallest");
  render(sky, 20, 1500, 0, 8, near, 1);          capture("Knots");
  {   // a crowded sky: the darts get smaller; planes on the ground are one dim pixel
    std::vector<radar::Plane> crowd;
    for (int i = 0; i < 24; i++) crowd.push_back(plane("c", "KLM1", "A320", 3 + (i * 7) % 17, i * 47 % 360, i * 83 % 360, 300, i % 6 == 0 ? radar::kGround : 3000 + i * 1500));
    render(crowd, 20, 1500, 0, 2, near);              capture("Crowded sky: small darts, planes on the ground as dim pixels");
  }
  render({}, 20, 700, 0, -1, near);                 capture("No planes: only the sweep, the time on top");
  render({}, 20, 2800, 0, -1, {});                  capture("No planes, no airports");
  return 0;
}
