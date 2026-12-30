"""What the screen says about each medicine. The dispenser controller, not this file, decides whether a dose is allowed."""

# Short plain-language versions of each product's Drug Facts. Have a pharmacist check them with controller/src/medicines.h.
MEDICINES = [
    {"id": 1, "name": "Ibuprofen", "brand": "like Motrin IB", "dose": "1 tablet, 200 mg", "for": "Pain and fever",
     "warning_signs": ["Black or bloody stools, vomiting blood, or stomach pain that won't stop", "Chest pain, trouble breathing, weakness on one side, or slurred speech",
                       "Hives, swelling of the face, wheezing, or skin blisters"],
     "take": "Take it with food or milk if it upsets your stomach.", "stop": "See a doctor if pain lasts over 10 days or fever over 3 days.", "same": "ibuprofen, naproxen or aspirin (Motrin, Advil, Aleve)"},
    {"id": 2, "name": "Acetaminophen", "brand": "like Tylenol Regular Strength", "dose": "2 tablets, 325 mg each", "for": "Pain and fever",
     "warning_signs": ["Skin reddening, blisters or a rash", "A severe sore throat with fever, headache, rash or vomiting"],
     "take": "Take both tablets with water.", "stop": "See a doctor if pain lasts over 10 days or fever over 3 days.", "same": "acetaminophen, including in cold and flu medicine (Tylenol, NyQuil, DayQuil)"},
    {"id": 3, "name": "Naproxen sodium", "brand": "like Aleve", "dose": "1 tablet, 220 mg", "for": "Pain and fever, lasts longer",
     "warning_signs": ["Black or bloody stools, vomiting blood, or stomach pain that won't stop", "Chest pain, trouble breathing, weakness on one side, or slurred speech",
                       "Hives, swelling of the face, wheezing, or skin blisters"],
     "take": "Take it with a full glass of water.", "stop": "See a doctor if pain lasts over 10 days or fever over 3 days.", "same": "ibuprofen, naproxen or aspirin (Motrin, Advil, Aleve)"},
    {"id": 4, "name": "Cetirizine", "brand": "like Zyrtec", "dose": "1 tablet, 10 mg", "for": "Allergies: sneezing, itching, runny nose",
     "warning_signs": ["Hives, swelling of the face, or trouble breathing"],
     "take": "It can make you drowsy. Don't drink alcohol, and take care if you drive.", "stop": "One in 24 hours is the most you can take.", "same": "allergy medicine (Zyrtec, Benadryl, Claritin, Allegra)"},
    {"id": 5, "name": "Famotidine", "brand": "like Pepcid AC", "dose": "1 tablet, 20 mg", "for": "Heartburn",
     "warning_signs": ["Trouble or pain swallowing", "Vomiting blood, or bloody or black stools", "Chest pain, or pain spreading to the arm, neck or shoulder, with sweating or lightheadedness"],
     "take": "Swallow it with water. Don't chew it.", "stop": "See a doctor if you need it for over 14 days.", "same": "acid reducers (Pepcid, Prilosec, Nexium)"},
    {"id": 6, "name": "Calcium carbonate", "brand": "like Tums", "dose": "2 chewable tablets, 750 mg each", "for": "Upset stomach and heartburn",
     "warning_signs": ["Vomiting blood, or bloody or black stools", "Chest pain, or pain spreading to the arm, neck or shoulder"],
     "take": "Chew both tablets fully.", "stop": "See a doctor if you need it for over 2 weeks.", "same": "antacids (Tums, Rolaids, Mylanta)"},
    {"id": 7, "name": "Loperamide", "brand": "like Imodium A-D", "dose": "1 tablet, 2 mg", "for": "Diarrhea",
     "warning_signs": ["Bloody or black stools", "Fever, or mucus in the stool", "Fainting, or a fast or uneven heartbeat"],
     "take": "Drink plenty of clear fluids. Never take more than allowed, as it can cause serious heart problems.", "stop": "See a doctor if it lasts over 2 days.", "same": "diarrhea medicine (Imodium)"},
    {"id": 8, "name": "Guaifenesin", "brand": "like Mucinex, short-acting", "dose": "1 tablet, 400 mg", "for": "Chesty cough",
     "warning_signs": ["Cough with fever, rash or a headache that won't go away"],
     "take": "Take it with a full glass of water.", "stop": "See a doctor if the cough lasts over 7 days or comes back.", "same": "cough medicine with guaifenesin (Mucinex, Robitussin)"},
]
BY_ID = {m["id"]: m for m in MEDICINES}

Q_SAME_CLASS, Q_NEW_HEALTH, Q_WARNING_SIGN, Q_ALCOHOL = 1, 2, 4, 8


def questions(med: dict) -> list[dict]:
    q = [
        {"bit": Q_SAME_CLASS, "text": f"In the last 24 hours, have you taken any {med['same']} that you haven't told this kiosk about?", "list": []},
        {"bit": Q_WARNING_SIGN, "text": "Do you have any of these now?", "list": med["warning_signs"]},
        {"bit": Q_NEW_HEALTH, "text": "Has anything changed since your profile was last checked?", "list": ["Pregnancy or breastfeeding", "A new illness or allergy", "Any new medicine"]},
    ]
    if med["id"] == 4:
        q.append({"bit": Q_ALCOHOL, "text": "Have you had alcohol, or are you about to drive?", "list": []})
    return q


FLAGS = [
    "Allergy to ibuprofen, naproxen, aspirin or any pain reliever", "Allergy to acetaminophen", "Allergy to cetirizine or hydroxyzine",
    "Allergy to famotidine or other acid reducers", "Allergy to antacids", "Allergy to loperamide", "Allergy to guaifenesin", "Pregnant, or might be",
    "Breastfeeding", "Heart disease, high blood pressure or heart surgery", "Kidney disease", "Liver disease", "Ulcers, stomach bleeding or lasting stomach problems",
    "Asthma", "Has had a stroke", "Takes a blood thinner or steroid", "Abnormal heart rhythm", "Takes sedatives or tranquilizers", "3 or more alcoholic drinks a day",
    "Takes a diuretic (water pill)", "Takes any prescription medicine", "Lasting cough, as with smoking or emphysema",
]

REASONS = {
    "BAD_REQUEST": "That request didn't make sense to the dispenser.",
    "BUSY": "The dispenser is busy. Try again in a moment.",
    "FAULTED": "The dispenser has locked itself after a problem. An adult needs to open the service door and check it.",
    "DOOR_OPEN": "The service door is open. Close and lock it first.",
    "DOOR_CLOSED": "Open the service door with the key first.",
    "CLOCK_BAD": "The dispenser isn't sure of the time, so it can't tell when your last dose was. An adult needs to set it.",
    "WHO": "The dispenser doesn't know this person.",
    "PIN_NOT_SET": "This person has no PIN yet. An adult can set one with the service door open.",
    "PIN_WRONG": "That PIN isn't right.",
    "PIN_LOCKED": "Too many wrong PINs.",
    "REVIEW_DUE": "This profile hasn't been checked for 90 days. An adult needs to look over it with the service door open.",
    "TOO_YOUNG": "This kiosk never gives medicine to anyone under 12. Children need doses set by age and weight, so ask a doctor or pharmacist.",
    "NEED_ADULT": "An adult has to approve this.",
    "ADULT_PIN": "The adult's PIN isn't right.",
    "NEVER": "Your profile lists an allergy to this kind of medicine. Don't take it.",
    "ASK_DOCTOR": "Because of something in your profile, ask a doctor or pharmacist before you take this.",
    "ANSWERS_MISSING": "Please answer every question.",
    "ANSWERED_YES": "Because you answered yes, check with a doctor or pharmacist before you take this.",
    "TOO_SOON": "It's too soon after your last dose.",
    "DAY_LIMIT": "You've reached the most you can take in 24 hours.",
    "TOO_MANY_DAYS": "You've needed this for too many days in a row. It's time to see a doctor.",
    "EMPTY_LANE": "This one has run out.",
    "EXPIRED": "This stock is past its date. An adult needs to replace it.",
    "TOO_HOT": "The medicine is outside its safe storage temperature.",
    "TRAY_FULL": "The hatch isn't empty, or isn't turned all the way back. Clear it first.",
    "SENSOR_BAD": "One of the dispenser's sensors isn't working, so it won't run.",
    "LOG_FULL": "The dose log is full.",
    "SAVE_FAILED": "The dispenser couldn't save its log, so it won't run.",
    "CONFIRM_TIMEOUT": "Nobody pressed the button, so it stopped.",
    "CANCELLED": "Stopped. Nothing was given.",
    "PROFILE_GAP": "Your MyChart record lists something that your kiosk profile doesn't. An adult needs to update your profile first, with the service door open.",
    "LINK": "The dispenser isn't answering.",
}
