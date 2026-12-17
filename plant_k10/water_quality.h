// Water source analysis: is the tank water fit for this plant, what is wrong,
// and how to fix it. Plus when to tell the owner on Telegram.
// Pure logic, unit-tested on the host.
#pragma once
#include <stdint.h>
#include "plant_logic.h"
#include "report_text.h"

enum WaterIssue : uint8_t {
  WATER_ISSUE_PH_LOW = 1 << 0,
  WATER_ISSUE_PH_HIGH = 1 << 1,
  WATER_ISSUE_CLOUDY = 1 << 2,   // somewhat turbid
  WATER_ISSUE_DIRTY = 1 << 3,    // clearly dirty
  WATER_ISSUE_TURBIDITY_SENSOR = 1 << 4,  // no turbidity signal: cannot judge clarity
};

const uint8_t WATER_UNSUITABLE_MASK =
    WATER_ISSUE_PH_LOW | WATER_ISSUE_PH_HIGH | WATER_ISSUE_CLOUDY | WATER_ISSUE_DIRTY;

// Bitmask of WaterIssue; 0 means the water suits the plant.
inline uint8_t assessWater(const PlantReadings &r, const PlantProfile &p) {
  uint8_t issues = 0;
  if (r.ph < p.phMin) issues |= WATER_ISSUE_PH_LOW;
  if (r.ph > p.phMax) issues |= WATER_ISSUE_PH_HIGH;
  if (turbiditySensorFault(r.turbidityMv)) issues |= WATER_ISSUE_TURBIDITY_SENSOR;
  else if (r.turbidityMv < TURBIDITY_DIRTY_MV) issues |= WATER_ISSUE_DIRTY;
  else if (r.turbidityMv < TURBIDITY_CLEAR_MV) issues |= WATER_ISSUE_CLOUDY;
  return issues;
}

// Full analysis with remedies (Telegram, UTF-8 Vietnamese).
inline void buildWaterReport(const PlantReadings &r, const PlantProfile &p, char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  uint8_t issues = assessWater(r, p);
  const char *verdict = (issues & WATER_UNSUITABLE_MASK) ? "Nước trong bể CHƯA phù hợp"
                        : issues                           ? "Chưa đánh giá đầy đủ được nước trong bể"
                                                           : "Nước trong bể phù hợp";
  appendf(out, size, &used, "[Nguồn nước] %s cho cây %s\n", verdict, p.name);
  appendf(out, size, &used, "- pH: %.1f (cây cần %.1f-%.1f)\n- Độ đục: %.2fV (%s)\n", r.ph, p.phMin, p.phMax,
          r.turbidityMv / 1000.0f, judgeTurbidity(r.turbidityMv).text);
  if (!issues) {
    appendf(out, size, &used, "Có thể dùng nước này để tưới.");
    return;
  }
  appendf(out, size, &used, "Cách xử lý:\n");
  if (issues & WATER_ISSUE_TURBIDITY_SENSOR) {
    appendf(out, size, &used, "- Cảm biến độ đục không có tín hiệu: kiểm tra giắc cắm đầu dò, gạt công tắc D/A "
            "sang A, rồi dùng /watercheck để đo lại.\n");
  }
  if (issues & WATER_ISSUE_DIRTY) {
    appendf(out, size, &used, "- Nước bẩn: thay toàn bộ nước, cọ rửa bể, đậy nắp bể để tránh bụi và rêu tảo; "
            "kiểm tra lại nguồn cấp nước.\n");
  }
  if (issues & WATER_ISSUE_CLOUDY) {
    appendf(out, size, &used, "- Nước hơi đục: để lắng 12-24 giờ rồi chỉ dùng phần nước trong phía trên, hoặc "
            "lọc qua vải sạch, bông, cát sỏi.\n");
  }
  if (issues & WATER_ISSUE_PH_LOW) {
    appendf(out, size, &used, "- Nước hơi chua (pH thấp): dùng nước máy để qua đêm cho bay khí, hoặc pha rất ít "
            "baking soda (khoảng 1/4 thìa cà phê cho 4 lít), khuấy đều rồi đo lại.\n");
  }
  if (issues & WATER_ISSUE_PH_HIGH) {
    appendf(out, size, &used, "- Nước hơi kiềm (pH cao): pha vài giọt giấm ăn hoặc nước cốt chanh cho mỗi lít, "
            "khuấy đều rồi đo lại; nước mưa sạch thường có pH thấp hơn.\n");
  }
  if (issues & (WATER_ISSUE_PH_LOW | WATER_ISSUE_PH_HIGH)) {
    appendf(out, size, &used, "Lưu ý: cảm biến pH chưa hiệu chuẩn, hãy kiểm tra lại bằng giấy quỳ hoặc bút đo "
            "pH trước khi xử lý nước.");
  }
}

// ---- When to notify ----

const unsigned long WATER_BAD_STABLE_MS = 60UL * 1000UL;        // problem must persist
const unsigned long WATER_OK_STABLE_MS = 5UL * 60UL * 1000UL;   // fix must persist
const unsigned long WATER_REMIND_MS = 6UL * 60UL * 60UL * 1000UL;

enum WaterNotice : uint8_t { WATER_NOTICE_NONE, WATER_NOTICE_PROBLEM, WATER_NOTICE_RESOLVED };

struct WaterMonitor {
  uint8_t candidate = 0;          // latest observed issue set
  unsigned long candidateSince = 0;
  uint8_t notified = 0;           // issue set last reported (0 = none/fixed)
  unsigned long notifiedAt = 0;
};

// Call once per reading while the node is online. Reports a problem when a
// steady issue set differs from what was last reported (or as a periodic
// reminder), and reports recovery once the water has stayed fine.
inline WaterNotice waterMonitorUpdate(WaterMonitor &m, uint8_t issues, unsigned long now) {
  if (issues != m.candidate) {
    m.candidate = issues;
    m.candidateSince = now;
  }
  unsigned long steady = now - m.candidateSince;
  if (issues == 0) {
    if (m.notified == 0 || steady < WATER_OK_STABLE_MS) return WATER_NOTICE_NONE;
    m.notified = 0;
    m.notifiedAt = now;
    return WATER_NOTICE_RESOLVED;
  }
  if (steady < WATER_BAD_STABLE_MS) return WATER_NOTICE_NONE;
  bool changed = issues != m.notified;
  bool remind = !changed && now - m.notifiedAt >= WATER_REMIND_MS;
  if (!changed && !remind) return WATER_NOTICE_NONE;
  m.notified = issues;
  m.notifiedAt = now;
  return WATER_NOTICE_PROBLEM;
}
