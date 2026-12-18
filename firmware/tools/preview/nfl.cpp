// Renders the NFL face's pages with the real drawing code and made-up games.
// Usage: nfl <output folder>; writes one PPM per scene and scenes.tsv (file, caption). UM_PANEL_ROWS=32 renders the 64x32 pages.
#include <Arduino.h>
#include <fstream>
#include <string>
#include "NflRenderer.h"
#include <FaceKit.h>

unsigned long millis() { return 0; }
namespace ezt { time_t fakeNow = 0; }
void (*onFlip)(MatrixPanel_I2S_DMA *) = nullptr;

static MatrixPanel_I2S_DMA display;
static ClockTime clockTime;
static std::string outDir;
static std::ofstream scenes;
static int sceneNumber = 0;

static void capture(const char *caption) {
  char name[32];
  snprintf(name, sizeof(name), "scene-%02d.ppm", sceneNumber++);
  FILE *f = fopen((outDir + "/" + name).c_str(), "wb");
  if (!f) { perror(name); exit(1); }
  fprintf(f, "P6\n64 %d\n255\n", layout::height);
  for (int y = 0; y < layout::height; y++)
    for (int x = 0; x < 64; x++) {
      uint16_t c = display.getPixel(x, y);
      unsigned char rgb[] = {(unsigned char)((c >> 11) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
      fwrite(rgb, 1, sizeof(rgb), f);
    }
  fclose(f);
  scenes << name << '\t' << caption << '\n';
  display.fillScreen(0);
}

static nfl::Game game(const char *away, const char *home, int as, int hs, nfl::State state, int quarter, const char *clock, uint16_t ac, uint16_t hc) {
  nfl::Game g;
  strlcpy(g.away, away, sizeof(g.away)); strlcpy(g.home, home, sizeof(g.home));
  g.awayScore = as; g.homeScore = hs; g.state = state; g.quarter = quarter; strlcpy(g.clock, clock, sizeof(g.clock));
  g.awayColor = ac; g.homeColor = hc;
  strlcpy(g.awayRecord, "5-2", sizeof(g.awayRecord)); strlcpy(g.homeRecord, "4-3", sizeof(g.homeRecord));
  g.start = 1793058000 + 3600;
  return g;
}

static void table(nfl::Table &t, const char *const *names, const int *wins) {
  for (int i = 0; i < 16; i++) {
    strlcpy(t.rows[i].abbr, names[i], sizeof(t.rows[i].abbr));
    t.rows[i].wins = wins[i]; t.rows[i].losses = 16 - wins[i] - 1; t.rows[i].seed = i + 1;
    strlcpy(t.rows[i].streak, i % 2 ? "L1" : "W3", sizeof(t.rows[i].streak));
  }
  t.count = 16;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: nfl <folder>\n"); return 2; }
  outDir = argv[1];
  scenes.open(outDir + "/scenes.tsv");
  clockTime.hour = 21; clockTime.minute = 34; clockTime.utcOffset = 3600;

  nfl::Snapshot snap;
  nfl::Game live = game("KC", "GB", 17, 14, nfl::Live, 3, "4:12", 0xF800, 0x07E0);
  live.possession = 1; live.down = 3; live.distance = 7; live.fieldPos = 72; strlcpy(live.spot, "GB 28", sizeof(live.spot));
  live.periods = 3; live.awayPoints[0] = 7; live.awayPoints[1] = 3; live.awayPoints[2] = 7; live.homePoints[0] = 0; live.homePoints[1] = 14; live.homePoints[2] = 0;
  nfl::Game between = game("DAL", "PHI", 21, 24, nfl::Final, 4, "0:00", 0x001F, 0x07E0);
  nfl::Game coming = game("BUF", "MIA", 0, 0, nfl::Pre, 0, "", 0x001F, 0x07FF);
  snap.games[0] = live; snap.games[1] = between; snap.games[2] = coming; snap.count = 3; snap.live = 1;
  const char *afcNames[16] = {"KC", "BUF", "BAL", "HOU", "PIT", "LAC", "DEN", "IND", "MIA", "CIN", "NYJ", "CLE", "JAX", "TEN", "LV", "NE"};
  const char *nfcNames[16] = {"DET", "PHI", "MIN", "TB", "GB", "SEA", "LAR", "WSH", "ATL", "SF", "ARI", "CHI", "DAL", "NO", "CAR", "NYG"};
  const int wins[16] = {12, 11, 10, 10, 9, 9, 8, 8, 7, 7, 6, 5, 5, 4, 3, 2};
  table(snap.afc, afcNames, wins); table(snap.nfc, nfcNames, wins);
  const char *teams[][2] = {{"KC", "LV"}, {"SF", "SEA"}, {"NYG", "DAL"}, {"CHI", "DET"}, {"NE", "NYJ"}, {"DEN", "LAC"}};
  for (int i = 0; i < 6; i++) { strlcpy(snap.next[i].away, teams[i][0], 5); strlcpy(snap.next[i].home, teams[i][1], 5); snap.next[i].start = 1793058000 + 86400 * (1 + i / 3) + i * 3600; }
  snap.nextCount = 6;
  const char *fav = "KC,GB";

#if UM_PANEL_ROWS < 64
  nflview::drawGameShort(display, live, &clockTime, false, false, true);              capture("Live game, the favourite team");
  nflview::drawGameShort(display, between, &clockTime, false, false, false);          capture("A finished game");
  nflview::drawGameShort(display, coming, &clockTime, false, false, false);           capture("A game to come");
  nflview::drawLineScoreShort(display, live, &clockTime);                             capture("Line score");
  nflview::drawUpcomingShort(display, snap, fav, &clockTime, 0, 6000);                capture("Upcoming, first moment");
  nflview::drawUpcomingShort(display, snap, fav, &clockTime, 4000, 6000);             capture("Upcoming, later");
  nflview::drawStandingsShort(display, snap.afc, true, fav, 0);                       capture("AFC table");
  nflview::drawStandingsShort(display, snap.nfc, false, fav, 1);                      capture("NFC table, page 2");
#else
  nflview::drawGame(display, live, &clockTime, 1000, false, false, true);             capture("Live game");
  nflview::drawLineScore(display, live, &clockTime, 1000);                            capture("Line score");
  nflview::drawUpcoming(display, snap, fav, &clockTime, 1000, 0, 6000);               capture("Upcoming");
  nflview::drawStandings(display, snap.afc, true, fav, 0, &clockTime, 1000);          capture("AFC table");
#endif
  for (uint32_t ms : {500u, 4000u, 9000u}) {
    nflview::drawClock(display, &clockTime, ms, &snap.next[0]);                       capture("Big clock");
  }
  return 0;
}
