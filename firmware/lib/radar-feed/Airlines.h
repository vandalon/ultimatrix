// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace radar {

// ICAO airline designator (the first three letters of a callsign) -> IATA code (the letters of a flight number on a ticket)
struct Airline { char icao[4]; char iata[3]; };
inline constexpr Airline kAirlines[] = {
  {"AAL","AA"},{"ACA","AC"},{"AEA","UX"},{"AEE","A3"},{"AFL","SU"},{"AFR","AF"},{"AIC","AI"},{"AMX","AM"},{"ANA","NH"},{"ANZ","NZ"},
  {"ARG","AR"},{"ASA","AS"},{"AUA","OS"},{"AVA","AV"},{"AXM","AK"},{"AZA","AZ"},{"BAW","BA"},{"BBC","BG"},{"BCS","QY"},{"BEL","SN"},
  {"BTI","BT"},{"CAL","CI"},{"CCA","CA"},{"CES","MU"},{"CFG","DE"},{"CLX","CV"},{"CPA","CX"},{"CSN","CZ"},{"CTN","OU"},{"DAL","DL"},
  {"DLH","LH"},{"EDV","9E"},{"EDW","WK"},{"EIN","EI"},{"EJU","EC"},{"ELY","LY"},{"ETD","EY"},{"ETH","ET"},{"EWG","EW"},{"EXS","LS"},
  {"EZS","DS"},{"EZY","U2"},{"FDX","FX"},{"FIN","AY"},{"GFA","GF"},{"GIA","GA"},{"HAL","HA"},{"HVN","VN"},{"IBE","IB"},{"IBS","I2"},
  {"ICE","FI"},{"IGO","6E"},{"JAL","JL"},{"JBU","B6"},{"JST","JQ"},{"KAL","KE"},{"KLM","KL"},{"KQA","KQ"},{"LAN","LA"},{"LOT","LO"},
  {"MAS","MH"},{"MSR","MS"},{"NAX","DY"},{"NCA","KZ"},{"OMA","WY"},{"PAL","PR"},{"PGT","PC"},
  {"QFA","QF"},{"QTR","QR"},{"RAM","AT"},{"RJA","RJ"},{"ROT","RO"},{"RPA","YX"},{"RYR","FR"},{"SAA","SA"},{"SAS","SK"},{"SBI","S7"},
  {"SIA","SQ"},{"SKW","OO"},{"SVA","SV"},{"SWA","WN"},{"SWR","LX"},{"TAM","JJ"},{"TAP","TP"},{"TAR","TU"},{"THA","TG"},{"THY","TK"},
  {"TOM","BY"},{"TSC","TS"},{"TVF","TO"},{"TVS","QS"},{"UAE","EK"},{"UAL","UA"},{"UPS","5X"},{"VIR","VS"},{"VJC","VJ"},{"VLG","VY"},
  {"VOZ","VA"},{"WJA","WS"},{"WZZ","W6"},{"WUK","W9"},
};
constexpr size_t kAirlineCount = sizeof(kAirlines) / sizeof(kAirlines[0]);

// "DLH954" -> "LH954", "KLM1234" -> "KL1234"; callsigns that are not an airline and a number (registrations, military, unknown airlines) stay as they are
inline void iataFlight(const char *callsign, char *out, size_t size) {
  size_t length = strlen(callsign);
  if (length > 3 && size > 3 && callsign[3] >= '0' && callsign[3] <= '9') {
    for (size_t i = 0; i < kAirlineCount; i++) {
      if (strncmp(kAirlines[i].icao, callsign, 3)) continue;
      snprintf(out, size, "%s%s", kAirlines[i].iata, callsign + 3);
      return;
    }
  }
  snprintf(out, size, "%s", callsign);
}

}  // namespace radar
