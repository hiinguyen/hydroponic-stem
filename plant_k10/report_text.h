// Builds the text sent to the AI model and to Telegram from one set of
// readings. Pure functions over fixed buffers so they run on the K10 and in
// host tests alike.
#pragma once
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "plant_logic.h"

enum ReportReason : uint8_t { REPORT_PERIODIC, REPORT_BUTTON };

static const char AI_SYSTEM_PROMPT[] =
    "Ban la tro ly cham soc cay trong. Dua tren so lieu cam bien, hay danh gia "
    "tinh trang cay, chi ra van de quan trong nhat va viec nguoi dung nen lam "
    "ngay. Tra loi bang tieng Viet co dau, van ban thuong (khong markdown), toi "
    "da 120 tu.";

inline const char *reportReasonText(ReportReason reason) {
  switch (reason) {
    case REPORT_BUTTON: return "Bao cao theo yeu cau";
    default: return "Bao cao dinh ky";
  }
}

// Appends printf-formatted text at out[*used], never past size. Truncates
// silently: the caller's buffer bounds the message length.
__attribute__((format(printf, 4, 5)))
inline void appendf(char *out, size_t size, size_t *used, const char *fmt, ...) {
  if (*used >= size) return;
  va_list args;
  va_start(args, fmt);
  int w = vsnprintf(out + *used, size - *used, fmt, args);
  va_end(args);
  if (w < 0) return;
  *used = (*used + (size_t)w < size) ? *used + (size_t)w : size;
}

// Sensor block shared by the AI prompt and the Telegram message.
inline void appendReadings(const PlantReadings &r, const PlantProfile &p, char *out, size_t size, size_t *used) {
  if (r.nodeOnline) {
    if (r.soilFault) appendf(out, size, used, "- Do am dat: loi cam bien\n");
    else appendf(out, size, used, "- Do am dat: %u%% (%s)\n", (unsigned)r.soilPct, judgeSoil(r.soilPct, p).text);
    appendf(out, size, used, "- Be nuoc: %s\n", judgeTank(r.tankHasWater).text);
    appendf(out, size, used, "- pH nuoc: %.1f (%s, chua hieu chuan)\n", r.ph, judgePh(r.ph, p).text);
    appendf(out, size, used, "- Do duc: %.2fV (%s; dien ap cao = nuoc trong)\n",
            r.turbidityMv / 1000.0f, judgeTurbidity(r.turbidityMv).text);
    appendf(out, size, used, "- Thoi tiet: %s\n", judgeRain(r.raining).text);
    appendf(out, size, used, "- Bom: %s%s\n", r.pumpOn ? "dang tuoi" : "tat",
            r.waterLimit ? " (da tuoi toi da trong gio)" : "");
  } else {
    appendf(out, size, used, "- Mat ket noi Arduino: khong co so lieu dat/nuoc/mua\n");
  }
  if (r.climateValid) {
    appendf(out, size, used, "- Nhiet do: %.1fC (%s)\n", r.tempC, judgeTemperature(r.tempC, p).text);
    appendf(out, size, used, "- Do am khong khi: %.0f%% (%s)\n", r.airHumidityPct,
            judgeAirHumidity(r.airHumidityPct, p).text);
  }
  appendf(out, size, used, "- Anh sang: %u lux (%s)\n", (unsigned)r.lightLux, judgeLight(r.lightLux, p).text);
}

inline void appendProfile(const PlantProfile &p, char *out, size_t size, size_t *used) {
  appendf(out, size, used,
          "Loai cay: %s%s\nNguong phu hop: do am dat %u-%u%%, pH %.1f-%.1f, nhiet do %.0f-%.0fC, "
          "do am khong khi %.0f-%.0f%%, anh sang %u-%u lux\n",
          p.name, p.custom ? "" : " (chua cai loai cay)", (unsigned)p.soilMin, (unsigned)p.soilMax,
          p.phMin, p.phMax, p.tempMin, p.tempMax, p.humidityMin, p.humidityMax,
          (unsigned)p.lightMin, (unsigned)p.lightMax);
}

inline void buildAiPrompt(const PlantReadings &r, const PlantProfile &p, const char *extraContext, char *out,
                          size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendProfile(p, out, size, &used);
  appendf(out, size, &used, "So lieu cam bien hien tai:\n");
  appendReadings(r, p, out, size, &used);
  if (extraContext && extraContext[0]) appendf(out, size, &used, "%s", extraContext);
}

// Telegram text: reason + headline, readings, then the AI analysis or a note.
inline void buildTelegramMessage(const PlantReadings &r, const PlantProfile &p, ReportReason reason,
                                 const char *analysis, char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendf(out, size, &used, "[Tro ly cay trong] %s - %s\n%s\n\n", reportReasonText(reason), p.name,
          headlineAdvice(r, p).text);
  appendReadings(r, p, out, size, &used);
  if (analysis && analysis[0]) appendf(out, size, &used, "\nPhan tich AI:\n%s", analysis);
  else appendf(out, size, &used, "\n(Khong lay duoc phan tich AI)");
}

// ---- /tree command ----

// Asks the model for a care profile as strict JSON (parsed by parseProfileJson).
static const char PROFILE_SYSTEM_PROMPT[] =
    "Ban la chuyen gia nong nghiep. Nguoi dung gui ten mot loai cay. Chi tra ve "
    "DUY NHAT mot doi tuong JSON, khong them chu nao khac, theo dung mau:\n"
    "{\"found\":true,\"name\":\"ten cay tieng Viet co dau\",\"name_ascii\":\"ten khong dau\","
    "\"soil_min\":40,\"soil_max\":70,\"ph_min\":6.0,\"ph_max\":7.0,\"temp_min\":18,"
    "\"temp_max\":32,\"humidity_min\":50,\"humidity_max\":80,\"light_min\":2000,"
    "\"light_max\":30000,\"tip\":\"mot cau loi khuyen cham soc\"}\n"
    "soil_min/soil_max: do am dat (%) cay ua thich, 0 = dat kho hoan toan, 100 = "
    "ngap nuoc; he thong se tuoi khi do am duoi soil_min. temp: do C. humidity: do "
    "am khong khi %. light: lux. Neu khong phai ten mot loai cay, tra ve "
    "{\"found\":false}.";

const char HELP_TEXT[] =
    "Tro ly cay trong - cac lenh:\n"
    "/water - tuoi cay ngay (khoang 5 giay)\n"
    "/weather - du bao thoi tiet hom nay va ngay mai\n"
    "/watercheck - phan tich nguon nuoc trong be va cach cai thien\n"
    "/tree <ten cay> - cai loai cay, vi du: /tree rau muong\n"
    "/tree - xem loai cay va nguong hien tai\n"
    "Hoac nhan tin binh thuong, vi du: \"tuoi cay giup toi\", \"toi dang trong rau muong\", "
    "\"cay co can bon phan khong?\"";

// ---- Questions about the plant ----

// Free-text messages: the model picks an intent (an allow-list parsed by
// chat_intent.h) and, for questions, answers from the live readings.
static const char CHAT_SYSTEM_PROMPT[] =
    "Ban la tro ly cham soc cay trong qua Telegram. Doc tin nhan cua nguoi dung va tra ve "
    "DUY NHAT mot doi tuong JSON, khong them chu nao khac:\n"
    "{\"intent\":\"...\",\"plant\":\"...\",\"answer\":\"...\"}\n"
    "intent la mot trong:\n"
    "- \"water\": nguoi dung YEU CAU RO RANG tuoi cay ngay bay gio (vd: tuoi cay di, cho cay "
    "uong nuoc).\n"
    "- \"set_tree\": nguoi dung cho biet ho dang trong hoac muon doi sang loai cay nao; ghi ten "
    "cay vao plant.\n"
    "- \"show_tree\": hoi dang cai loai cay nao hoac nguong cham soc hien tai.\n"
    "- \"report\": yeu cau bao cao hoac tong hop tinh trang cay.\n"
    "- \"water_check\": hoi nuoc trong be co sach, co phu hop de tuoi khong, hoac cach xu ly "
    "nguon nuoc.\n"
    "- \"question\": moi truong hop khac, ke ca hoi co nen tuoi khong, cau phu dinh (dung tuoi, "
    "khong can tuoi) va khi khong chac chan.\n"
    "Su that ve he thong: bom TU DONG tuoi moi lan 5 giay khi do am dat duoi muc thap nhat cua "
    "nguong, nghi 60 giay giua hai lan, toi da 6 lan moi gio; khong tu tuoi khi dang mua hoac be "
    "het nuoc; nguoi dung chua tat duoc che do tu tuoi.\n"
    "Chi khi intent la question moi dien answer: tra loi dua vao so lieu cam bien, nguong va du "
    "bao thoi tiet ben duoi, chinh xac, than thien, bang tieng Viet co dau, van ban thuong (khong markdown), toi da "
    "150 tu; neu so lieu khong du de ket luan thi noi ro; neu khong lien quan den cay thi nhe "
    "nhang huong nguoi dung ve chu de cay. Trong answer khong bao gio noi rang da thuc hien "
    "hanh dong nao. He thong chi lam duoc: tuoi ngay, doi loai cay, xem loai cay, gui bao cao, "
    "phan tich nguon nuoc; "
    "neu nguoi dung muon viec khac (vd: tat tu dong tuoi, hen gio tuoi) thi noi ro he thong chua "
    "ho tro. Voi intent khac de answer rong.";

// `extraContext` (may be empty) is added before the message, e.g. the forecast.
inline void buildQuestionPrompt(const PlantReadings &r, const PlantProfile &p, const char *extraContext,
                                const char *question, char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendProfile(p, out, size, &used);
  appendf(out, size, &used, "So lieu cam bien hien tai:\n");
  appendReadings(r, p, out, size, &used);
  if (extraContext && extraContext[0]) appendf(out, size, &used, "%s", extraContext);
  appendf(out, size, &used, "\nTin nhan cua nguoi dung: %s", question);
}

// Telegram text for a line the plant just spoke aloud.
inline void buildVoiceNotice(const char *spokenLine, char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendf(out, size, &used, "[Cay noi] %s", spokenLine);
}

inline void buildProfileReply(const PlantProfile &p, const char *tip, char *out, size_t size) {
  size_t used = 0;
  if (size) out[0] = '\0';
  appendf(out, size, &used, "%s: %s\n", p.custom ? "Loai cay" : "Chua cai loai cay, dang dung nguong chung",
          p.name);
  appendf(out, size, &used, "- Do am dat: %u-%u%% (tu tuoi khi duoi %u%%)\n", (unsigned)p.soilMin,
          (unsigned)p.soilMax, (unsigned)p.soilMin);
  appendf(out, size, &used, "- pH nuoc: %.1f-%.1f\n", p.phMin, p.phMax);
  appendf(out, size, &used, "- Nhiet do: %.0f-%.0fC\n", p.tempMin, p.tempMax);
  appendf(out, size, &used, "- Do am khong khi: %.0f-%.0f%%\n", p.humidityMin, p.humidityMax);
  appendf(out, size, &used, "- Anh sang: %u-%u lux", (unsigned)p.lightMin, (unsigned)p.lightMax);
  if (tip && tip[0]) appendf(out, size, &used, "\nLoi khuyen: %s", tip);
}
