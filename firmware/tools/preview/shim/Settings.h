#pragma once
#include <Arduino.h>
#include <PacmanColors.h>
struct Settings {
  struct BinaryOptions { uint8_t hours = 0, minutes = 0, seconds = 0, day = 0, month = 0, unlit = 3, showSeconds = 1, showDate = 1, shape = 0, shapeMinutes = 0, shapeSeconds = 0, rows = 2; } binary;
  uint8_t matchSecs = 8;
  uint16_t resultMins = 120;
  String timezone = "Europe/Amsterdam";
  bool ballRoll = true;
  uint8_t timeStyle = 2;
  uint8_t numberFont = 1;
  bool showRankings = true;
  uint8_t displayHeight = 64;
  bool showF1 = false;
  bool f1Flags = false;
  bool f1Chequers = true;
  String f1Drivers;
  uint8_t color = 0;
  uint8_t pacmanClockColor = 0, clockMinutesColor = 0, clockShade = 0;
  uint8_t ghost1Color = 0, ghost2Color = 0, dotColor = 0;  // 0 = the face picks
  uint8_t arcHours = 0, arcMinutes = 0, arcScore = 0;  // Invaders and Pong: clock hours, clock minutes and score colours (pacmancolors list, 0 = the face's own); own NVS keys
  uint8_t pongDate = 1, pongDay = 1, pongLevel = 0;     // Pong: how well the computer plays against you, 0 novice to 3 expert; own NVS key
  uint8_t pongSpeed = 2;
  uint8_t pongBackdrop = 3;
  uint8_t beatStyle = 0;
  uint8_t tetrisStyle = 0, tetrisLevel = 5;
  bool tetrisRandom = true;
  uint8_t ghostColors[4] = {};
  uint8_t wordLang = 0;  // Time in Words: position in WORD_LANGUAGES
  uint16_t wallColor() const { return pacmancolors::wall(color); }
  uint16_t pacmanColor(uint8_t choice) const { return pacmancolors::sprite(choice); }
  uint16_t nightColor() const { return pacmancolors::night(color); }
  uint32_t pacmanColorKey() const { return pacmancolors::key(color, ghostColors, dotColor); }
  static Settings *getInstance() { static Settings p; return &p; }
};
