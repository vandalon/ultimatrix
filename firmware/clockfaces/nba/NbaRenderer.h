// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ClockTime.h>
#include "NbaTypes.h"
#include <PanelLayout.h>

// The pages of the NBA face. Everything is drawn through the facekit put/box helpers, so the face can slide one page
// over another; the same code renders the native previews.
namespace nbaview {

constexpr int kGamesPerPage = layout::height < 64 ? 3 : 4, kStandingsPerPage = layout::height < 64 ? 3 : 8;  // a 32-row panel shows three rows
constexpr uint32_t kBasketMs = 2600;

// What is behind a page. A page draws its own unless the face asked otherwise (backgroundDrawnByFace) and drew it itself: two pages
// that share a background then slide over it instead of taking it along.
enum Background : uint8_t { BgGame, BgQuarters, BgToday, BgNext, BgEast, BgWest, BgClock };
void drawBackground(MatrixPanel_I2S_DMA &d, Background background, uint32_t ms);
void backgroundDrawnByFace(bool yes);

// "LAL,BOS" favourites: is this team one
bool isFavourite(const char *favourites, const char *abbr);
bool hasFavourite(const char *favourites, const nba::Game &game);

// The games of today in the order of the list page: favourites, then live, coming and finished
int orderGames(const nba::Snapshot &snap, const char *favourites, int *out);
int gamePages(int count);
int fixturePages(const nba::Snapshot &snap, ClockTime *time);
uint16_t upcomingMs(const nba::Snapshot &snap, ClockTime *time, uint16_t pageMs);  // how long the scrolling list needs to pass once (at least pageMs)
int standingsPages(const nba::Table &table);

// One game, big: the time on top, both teams with record and score, the quarter and clock, a quarter bar at the bottom
void drawGame(MatrixPanel_I2S_DMA &d, const nba::Game &game, ClockTime *time, uint32_t ms, bool flashAway, bool flashHome, bool favourite, int page, int pages);
// The points of every quarter, and who won each
void drawQuarters(MatrixPanel_I2S_DMA &d, const nba::Game &game, ClockTime *time, uint32_t ms);
// Four games to a page, one line of teams and score and one of status
void drawToday(MatrixPanel_I2S_DMA &d, const nba::Snapshot &snap, const int *order, int count, const char *favourites, int page, ClockTime *time, uint32_t ms);
// The coming days
void drawUpcoming(MatrixPanel_I2S_DMA &d, const nba::Snapshot &snap, const char *favourites, int page, ClockTime *time, uint32_t ms, uint32_t elapsed = 0, uint32_t groupMs = 8000);
// The conference table, eight teams to a page
void drawStandings(MatrixPanel_I2S_DMA &d, const nba::Table &table, bool east, const char *favourites, int page, ClockTime *time, uint32_t ms);
// Without games: hours over minutes, a ball dribbling along the floor, and a line about what is next
void drawClock(MatrixPanel_I2S_DMA &d, ClockTime *time, uint32_t ms, const char *line);
// The line for that clock about the next game: "LAL-BOS 19:30" (the tip-off in the clock's own 12 or 24 hour format)
void nextGameLine(ClockTime *time, const nba::Fixture &fixture, char *out, size_t size);
// A basket: the ball into the net, +points and the new score (ms since it began, 0 to kBasketMs)
void drawBasket(MatrixPanel_I2S_DMA &d, const nba::Game &game, bool home, int points, uint32_t ms);

#if UM_PANEL_ROWS < 64
// The 32-row pages (TramDot text, see CompactBoard.h): title row, then two team rows or three list rows
void drawGameShort(MatrixPanel_I2S_DMA &d, const nba::Game &game, ClockTime *time, bool flashAway, bool flashHome, bool favourite);
void drawClockShort(MatrixPanel_I2S_DMA &d, ClockTime *time, uint32_t ms, const nba::Snapshot *snap = nullptr, const char *favourites = nullptr);
void drawQuartersShort(MatrixPanel_I2S_DMA &d, const nba::Game &game, ClockTime *time);
void drawTodayShort(MatrixPanel_I2S_DMA &d, const nba::Snapshot &snap, const int *order, int count, const char *favourites, int page, ClockTime *time);
void drawUpcomingShort(MatrixPanel_I2S_DMA &d, const nba::Snapshot &snap, const char *favourites, ClockTime *time, uint32_t elapsed, uint32_t groupMs);
void drawStandingsShort(MatrixPanel_I2S_DMA &d, const nba::Table &table, bool east, const char *favourites, int page);
#endif

}  // namespace nbaview
