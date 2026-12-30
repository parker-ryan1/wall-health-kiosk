// The medicine table. This is the only place dose limits live, and the only thing that decides them.
// Every number marked "label" is from the product's Drug Facts panel (sources in README.md).
// Every number marked "kiosk" is a stricter choice made for this design. Have a pharmacist check this file.
#pragma once
#include <stdint.h>

namespace kiosk {

// Drug classes. Two medicines that share a class count against each other.
enum : uint16_t { C_NSAID = 1, C_APAP = 2, C_ANTIHIST = 4, C_ACID = 8, C_ANTACID = 16, C_ANTIDIARR = 32, C_EXPECT = 64 };

// Things about a person, set with the service door open.
enum : uint32_t {
  F_ALLERGY_NSAID = 1u << 0,   // ibuprofen, naproxen, aspirin or any other pain reliever
  F_ALLERGY_APAP = 1u << 1,
  F_ALLERGY_ANTIHIST = 1u << 2,  // cetirizine or hydroxyzine
  F_ALLERGY_ACID = 1u << 3,      // famotidine or other acid reducers
  F_ALLERGY_ANTACID = 1u << 4,
  F_ALLERGY_LOPERAMIDE = 1u << 5,
  F_ALLERGY_GUAIFENESIN = 1u << 6,
  F_PREGNANT = 1u << 7,
  F_BREASTFEEDING = 1u << 8,
  F_HEART = 1u << 9,        // heart disease, high blood pressure, or heart surgery
  F_KIDNEY = 1u << 10,
  F_LIVER = 1u << 11,
  F_STOMACH = 1u << 12,     // ulcers, stomach bleeding, or lasting stomach problems
  F_ASTHMA = 1u << 13,
  F_STROKE = 1u << 14,
  F_THINNER = 1u << 15,     // blood thinner or steroid medicine
  F_RHYTHM = 1u << 16,      // abnormal heart rhythm
  F_SEDATIVE = 1u << 17,
  F_ALCOHOL = 1u << 18,     // 3 or more drinks a day
  F_DIURETIC = 1u << 19,
  F_ON_RX = 1u << 20,       // any prescription medicine
  F_LUNG = 1u << 21,        // lasting cough, as with smoking, asthma or emphysema
  F_ALL = (1u << 22) - 1
};

// Questions the person must answer on the screen each time. Any "yes" refuses.
enum : uint16_t {
  Q_SAME_CLASS = 1,    // Taken any other medicine of this kind in the last 24 hours, that isn't logged here?
  Q_NEW_HEALTH = 2,    // Anything new since your profile was checked: pregnancy, illness, allergy, medicine?
  Q_WARNING_SIGN = 4,  // Any of this medicine's warning signs now? (the screen lists them)
  Q_ALCOHOL = 8,       // Had alcohol, or about to drive? (drowsy medicine)
  Q_ALL = 15
};

struct Medicine {
  uint8_t id;            // lane number, 1 to 8
  const char* key;       // short name used on the wire
  uint16_t classes;
  uint8_t unitsPerTube;  // tablets in one tube, all in sealed packets
  uint8_t maxUnits24h;   // label
  uint32_t minGapSec;    // since the last dose of the same class
  uint8_t maxDays;       // days in a row before it says "see a doctor"; 0 is no limit
  uint8_t minAge;        // never below this from the kiosk
  uint8_t askFromAge;    // from this age it needs a doctor's OK; 0 is none
  uint32_t neverFlags;   // refused even with a doctor's OK on file
  uint32_t askFlags;     // refused unless a doctor's OK is on file
  uint16_t questions;
};

constexpr uint32_t HOUR = 3600;
constexpr uint32_t NSAID_ASK = F_PREGNANT | F_BREASTFEEDING | F_HEART | F_KIDNEY | F_LIVER | F_STOMACH | F_ASTHMA | F_STROKE |
                               F_THINNER | F_ALCOHOL | F_DIURETIC | F_ON_RX;

constexpr Medicine MEDICINES[8] = {
    // Ibuprofen 200 mg. Label: 1 caplet every 4 to 6 h, 6 in 24 h, pain over 10 days, ask from age 60.
    {1, "ibuprofen", C_NSAID, 1, 6, 4 * HOUR, 10, 12, 60, F_ALLERGY_NSAID, NSAID_ASK, Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
    // Acetaminophen 325 mg. Label: 2 tablets every 4 to 6 h, 10 in 24 h, 10 days.
    {2, "acetaminophen", C_APAP, 2, 10, 4 * HOUR, 10, 12, 0, F_ALLERGY_APAP,
     F_LIVER | F_THINNER | F_ALCOHOL | F_PREGNANT | F_BREASTFEEDING, Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
    // Naproxen sodium 220 mg. Label: 1 every 8 to 12 h, 3 in 24 h. Kiosk: no double first dose.
    {3, "naproxen", C_NSAID, 1, 3, 8 * HOUR, 10, 12, 60, F_ALLERGY_NSAID, NSAID_ASK, Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
    // Cetirizine 10 mg. Label: 1 in 24 h, ask from age 65.
    {4, "cetirizine", C_ANTIHIST, 1, 1, 24 * HOUR, 0, 12, 65, F_ALLERGY_ANTIHIST,
     F_LIVER | F_KIDNEY | F_SEDATIVE | F_PREGNANT | F_BREASTFEEDING, Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN | Q_ALCOHOL},
    // Famotidine 20 mg. Label: 1, up to 2 in 24 h, 14 days. Kiosk: 10 h apart, as the label gives no gap.
    {5, "famotidine", C_ACID, 1, 2, 10 * HOUR, 14, 12, 0, F_ALLERGY_ACID, F_KIDNEY | F_ON_RX | F_PREGNANT | F_BREASTFEEDING,
     Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
    // Calcium carbonate 750 mg. Label: 2 to 4 chews, 6 in 24 h, 2 weeks. Kiosk: 2 at a time, 2 h apart.
    {6, "calcium", C_ANTACID, 2, 6, 2 * HOUR, 14, 12, 0, F_ALLERGY_ANTACID, F_KIDNEY | F_ON_RX,
     Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
    // Loperamide 2 mg. Label: 2 then 1 after each loose stool, 4 in 24 h, 2 days. Kiosk: 1 at a time, 1 h apart.
    {7, "loperamide", C_ANTIDIARR, 1, 4, 1 * HOUR, 2, 12, 0, F_ALLERGY_LOPERAMIDE,
     F_LIVER | F_RHYTHM | F_HEART | F_ON_RX | F_PREGNANT | F_BREASTFEEDING, Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
    // Guaifenesin 400 mg. Label: 1 every 4 h, 6 in 24 h, cough over 7 days.
    {8, "guaifenesin", C_EXPECT, 1, 6, 4 * HOUR, 7, 12, 0, F_ALLERGY_GUAIFENESIN, F_LUNG | F_ASTHMA | F_PREGNANT | F_BREASTFEEDING,
     Q_SAME_CLASS | Q_NEW_HEALTH | Q_WARNING_SIGN},
};

inline const Medicine* medicineById(int id) { return id >= 1 && id <= 8 ? &MEDICINES[id - 1] : nullptr; }

}  // namespace kiosk
