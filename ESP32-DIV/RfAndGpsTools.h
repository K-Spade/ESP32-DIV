#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * Pure, host-testable RF Waterfall colormap, Flipper Zero (.sub) RAW pulse analyzer/codec,
 * and GPS Haversine / Bearing / NMEA RMC -> RTC Unix epoch / GPX 1.1 XML generators.
 * Also declares WifiWaterfall (2.4 GHz 14-channel Spectrum & Waterfall) when compiled for Arduino.
 */
namespace RfWaterfallPalette {

/** Map RSSI dBm (typically -105..-30 dBm) to a 16-bit RGB565 scientific thermal color. */
uint16_t rssiToHeat565(int dbm, int floorDbm = -105, int ceilDbm = -35);

} // namespace RfWaterfallPalette

namespace FlipperSubCodec {

struct PulseStats {
  size_t pulseCount = 0;
  uint32_t totalDurationUs = 0;
  uint32_t minPulseUs = 0;
  uint32_t maxPulseUs = 0;
  uint32_t shortTeUs = 0;     // Estimated short elemental pulse width (Te)
  uint32_t estBaudHz = 0;     // Estimated symbol rate
  uint8_t dutyPct = 0;        // High mark percentage (0..100)
  const char* modulationHint = "None";
};

/** Analyze signed microsecond pulse train (+mark, -space). */
void analyzePulses(const int32_t* pulsesUs, size_t count, PulseStats& out);

/** Serialize signed microsecond pulses into a standard Flipper Zero .sub RAW file. */
size_t formatRawSubFile(uint32_t freqHz, const int32_t* pulsesUs, size_t count,
                        char* outText, size_t maxOut);

/** Parse a Flipper Zero .sub RAW file into frequency (Hz) and signed microsecond pulses. */
size_t parseRawSubFile(const char* text, uint32_t& freqHzOut,
                       int32_t* pulsesOut, size_t maxPulses);

} // namespace FlipperSubCodec

namespace GpsGeoCodec {

/** Spherical Haversine distance between two WGS-84 coordinates in meters. */
double haversineMeters(double lat1Deg, double lon1Deg, double lat2Deg, double lon2Deg);

/** Initial forward azimuth (bearing) from point 1 to point 2 in degrees [0, 360). */
double initialBearingDeg(double lat1Deg, double lon1Deg, double lat2Deg, double lon2Deg);

/** 8-wind cardinal direction ("N", "NE", "E", "SE", "S", "SW", "W", "NW") for bearing degrees. */
const char* bearingToCardinal(double bearingDeg);

/**
 * Validate NMEA XOR checksum and parse $GPRMC / $GNRMC UTC time + date into Unix epoch
 * seconds and ISO-8601 UTC timestamp ("YYYY-MM-DDTHH:MM:SSZ").
 */
bool parseRmcUtcToUnix(const char* nmeaLine, int64_t& unixEpochOut, char (&iso8601Out)[25]);

/** GPX 1.1 streaming XML builders. */
size_t formatGpxHeader(char* out, size_t cap, const char* trackName);
size_t formatGpxTrkpt(char* out, size_t cap, double lat, double lon, double eleM, const char* isoTime);
size_t formatGpxFooter(char* out, size_t cap);

} // namespace GpsGeoCodec

#ifdef ARDUINO
namespace WifiWaterfall {
  void setup();
  void loop();
  void shutdown();
} // namespace WifiWaterfall
#endif
