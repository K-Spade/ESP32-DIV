"""Compile 33-language PROGMEM string catalog + 2-bpp anti-aliased GlyphAtlas (12px & 16px).

Generates:
  - ESP32-DIV/StrId.h
  - ESP32-DIV/Language.h
  - ESP32-DIV/Language.cpp
  - ESP32-DIV/UnicodeGlyphAssets.h
  - build-tools/i18n/sim_bundle.json (for the MK SIGNAL DIV V2.1 Simulator)
"""
from __future__ import annotations

import json
import os
import pathlib
import sys
import unicodedata
from PIL import Image, ImageDraw, ImageFont

ROOT = pathlib.Path(__file__).resolve().parent.parent
I18N_DIR = ROOT / "build-tools" / "i18n"
FW_DIR = ROOT / "ESP32-DIV"
sys.path.insert(0, str(I18N_DIR))

from patches_base8 import FIXES_BASE8, NEW_KEYS_BASE8
from langs_group1 import GROUP1_LANGS, GROUP1_TABLE
from langs_group1_ext import GROUP1_EXT
from langs_group2 import GROUP2_LANGS, GROUP2_TABLE
from langs_group3 import GROUP3_LANGS, GROUP3_TABLE
from langs_group4 import GROUP4_LANGS, GROUP4_TABLE
from langs_ext_rest import ENDONYMS, REST_LANGS, REST_TABLE, TOKEN_MAP_HI_AR, sc_to_tc
from new_features_i18n import LANG_KEYS_33, NEW_FEATURE_KEYS_33

# 33 UI Languages: (enum_name, iso_code, native_name, english_key_name, is_rtl, dict_key)
LANGUAGES = [
    ("English", "EN", "English", "English", False, "en"),
    ("Spanish", "ES", "Español", "Spanish", False, "es"),
    ("Russian", "RU", "Русский", "Russian", False, "ru"),
    ("Portuguese", "PT", "Português", "Portuguese", False, "pt"),
    ("Japanese", "JA", "日本語", "Japanese", False, "ja"),
    ("Thai", "TH", "ไทย", "Thai", False, "th"),
    ("Korean", "KO", "한국어", "Korean", False, "ko"),
    ("Chinese", "ZH", "简体中文", "Chinese", False, "zh_cn"),
    ("Czech", "CS", "Čeština", "Czech", False, "cs"),
    ("Slovak", "SK", "Slovenčina", "Slovak", False, "sk"),
    ("Polish", "PL", "Polski", "Polish", False, "pl"),
    ("German", "DE", "Deutsch", "German", False, "de"),
    ("French", "FR", "Français", "French", False, "fr"),
    ("Italian", "IT", "Italiano", "Italian", False, "it"),
    ("Dutch", "NL", "Nederlands", "Dutch", False, "nl"),
    ("Hungarian", "HU", "Magyar", "Hungarian", False, "hu"),
    ("Romanian", "RO", "Română", "Romanian", False, "ro"),
    ("Croatian", "HR", "Hrvatski", "Croatian", False, "hr"),
    ("Ukrainian", "UK", "Українська", "Ukrainian", False, "uk"),
    ("Bulgarian", "BG", "Български", "Bulgarian", False, "bg"),
    ("Greek", "EL", "Ελληνικά", "Greek", False, "el"),
    ("Turkish", "TR", "Türkçe", "Turkish", False, "tr"),
    ("Swedish", "SV", "Svenska", "Swedish", False, "sv"),
    ("Finnish", "FI", "Suomi", "Finnish", False, "fi"),
    ("Danish", "DA", "Dansk", "Danish", False, "da"),
    ("Norwegian", "NO", "Norsk", "Norwegian", False, "no"),
    ("Vietnamese", "VI", "Tiếng Việt", "Vietnamese", False, "vi"),
    ("Indonesian", "ID", "Indonesia", "Indonesian", False, "id"),
    ("Malay", "MS", "Melayu", "Malay", False, "ms"),
    ("Filipino", "TL", "Filipino", "Filipino", False, "tl"),
    ("TraditionalChinese", "TW", "繁體中文", "Traditional Chinese", False, "zh_tw"),
    ("Hindi", "HI", "हिन्दी", "Hindi", False, "hi"),
    ("Arabic", "AR", "العربية", "Arabic", True, "ar"),
]

BASE8_KEYS = ("en", "es", "ru", "pt", "ja", "th", "ko", "zh_cn")

# Automatic fallback phrase translator for minor diagnostic phrases in REST_LANGS
AUTO_WORD_SUBS: dict[str, list[tuple[str, str]]] = {
    "nl": [("NFC ", "NFC-"), ("Present a tag", "Houd tag voor"), ("Present an ", "Houd "), ("Reader unavailable", "Lezer niet beschikbaar"), ("Tag required", "Tag vereist"), ("Read tag", "Tag lezen"), ("Exit blocked", "Sluiten geblokkeerd"), ("power off", "schakel uit"), ("Press ", "Druk op "), ("Starting ", "Starten "), ("Looking for ", "Zoeken naar "), ("Finding ", "Zoeken naar "), ("No ", "Geen "), (" failed", " mislukt"), (" started", " gestart"), (" stopped", " gestopt"), ("already active", "al actief"), ("already inactive", "al gestopt"), ("Touch ", "Tik "), (" retry", " opnieuw"), (" unavailable", " niet beschikbaar"), (" not found", " niet gevonden"), (" overflow", " overloop"), (" low memory", " weinig geheugen"), ("Invalid ", "Ongeldige "), ("Nothing ", "Niets ")],
    "hu": [("Present a tag", "Érintsd oda a taget"), ("Reader unavailable", "Olvasó nem elérhető"), ("Tag required", "Tag szükséges"), ("Read tag", "Tag olvasása"), ("Exit blocked", "Kilépés tiltva"), ("Press ", "Nyomd: "), ("Starting ", "Indítás: "), ("Looking for ", "Keresés: "), ("Finding ", "Keresés: "), ("No ", "Nincs "), (" failed", " sikertelen"), (" started", " elindult"), (" stopped", " leállt"), ("already active", "már aktív"), ("already inactive", "már leállt"), ("Touch ", "Érintsd: "), (" unavailable", " nem elérhető"), (" not found", " nem található"), ("Invalid ", "Érvénytelen "), ("Nothing ", "Semmi ")],
    "ro": [("Present a tag", "Apropiați un tag"), ("Reader unavailable", "Cititor indisponibil"), ("Tag required", "Tag necesar"), ("Read tag", "Citește tag"), ("Exit blocked", "Ieșire blocată"), ("Press ", "Apăsați "), ("Starting ", "Pornire "), ("Looking for ", "Căutare "), ("Finding ", "Căutare "), ("No ", "Fără "), (" failed", " eșuat"), (" started", " pornit"), (" stopped", " oprit"), ("already active", "deja activ"), ("already inactive", "deja oprit"), ("Touch ", "Atingeți "), (" unavailable", " indisponibil"), (" not found", " negăsit"), ("Invalid ", "Invalid ")],
    "hr": [("Present a tag", "Prislonite tag"), ("Reader unavailable", "Čitač nedostupan"), ("Tag required", "Potreban tag"), ("Read tag", "Očitaj tag"), ("Exit blocked", "Izlaz blokiran"), ("Press ", "Pritisnite "), ("Starting ", "Pokretanje "), ("Looking for ", "Tražim "), ("Finding ", "Tražim "), ("No ", "Nema "), (" failed", " neuspjelo"), (" started", " pokrenut"), (" stopped", " zaustavljen"), ("already active", "već aktivan"), ("already inactive", "već zaustavljen"), ("Touch ", "Dodirnite "), (" unavailable", " nedostupno"), (" not found", " nije nađeno"), ("Invalid ", "Nevažeće ")],
    "sv": [("Present a tag", "Håll fram en tagg"), ("Reader unavailable", "Läsare saknas"), ("Tag required", "Tagg krävs"), ("Read tag", "Läs tagg"), ("Exit blocked", "Avslut blockerat"), ("Press ", "Tryck "), ("Starting ", "Startar "), ("Looking for ", "Söker "), ("Finding ", "Söker "), ("No ", "Ingen "), (" failed", " misslyckades"), (" started", " startad"), (" stopped", " stoppad"), ("already active", "redan aktiv"), ("already inactive", "redan inaktiv"), ("Touch ", "Tryck "), (" unavailable", " ej tillgänglig"), (" not found", " hittades ej"), ("Invalid ", "Ogiltig ")],
    "fi": [("Present a tag", "Näytä NFC-tunniste"), ("Reader unavailable", "Lukija ei vastaa"), ("Tag required", "Tunniste vaaditaan"), ("Read tag", "Lue tunniste"), ("Exit blocked", "Poistuminen estetty"), ("Press ", "Paina "), ("Starting ", "Käynnistetään "), ("Looking for ", "Etsitään "), ("Finding ", "Etsitään "), ("No ", "Ei "), (" failed", " epäonnistui"), (" started", " käynnistetty"), (" stopped", " pysäytetty"), ("already active", "jo käynnissä"), ("already inactive", "jo pysäytetty"), ("Touch ", "Napauta "), (" unavailable", " ei saatavilla"), (" not found", " ei löytynyt"), ("Invalid ", "Virheellinen ")],
    "da": [("Present a tag", "Hold et tag hen"), ("Reader unavailable", "Læser utilgængelig"), ("Tag required", "Tag påkrævet"), ("Read tag", "Læs tag"), ("Exit blocked", "Afslut blokeret"), ("Press ", "Tryk "), ("Starting ", "Starter "), ("Looking for ", "Søger efter "), ("Finding ", "Søger "), ("No ", "Ingen "), (" failed", " mislykkedes"), (" started", " startet"), (" stopped", " stoppet"), ("already active", "allerede aktiv"), ("already inactive", "allerede inaktiv"), ("Touch ", "Tryk "), (" unavailable", " utilgængelig"), (" not found", " ikke fundet"), ("Invalid ", "Ugyldig ")],
    "no": [("Present a tag", "Hold frem en brikke"), ("Reader unavailable", "Leser utilgjengelig"), ("Tag required", "Brikke kreves"), ("Read tag", "Les brikke"), ("Exit blocked", "Avslutt blokkert"), ("Press ", "Trykk "), ("Starting ", "Starter "), ("Looking for ", "Søker etter "), ("Finding ", "Søker "), ("No ", "Ingen "), (" failed", " feilet"), (" started", " startet"), (" stopped", " stoppet"), ("already active", "allerede aktiv"), ("already inactive", "allerede stoppet"), ("Touch ", "Trykk "), (" unavailable", " utilgjengelig"), (" not found", " ikke funnet"), ("Invalid ", "Ugyldig ")],
    "uk": [("Present a tag", "Піднесіть мітку"), ("Reader unavailable", "Зчитувач недоступний"), ("Tag required", "Потрібна мітка"), ("Read tag", "Зчитати мітку"), ("Exit blocked", "Вихід заблоковано"), ("Press ", "Натисніть "), ("Starting ", "Запуск "), ("Looking for ", "Пошук "), ("Finding ", "Пошук "), ("No ", "Немає "), (" failed", " помилка"), (" started", " запущено"), (" stopped", " зупинено"), ("already active", "вже активний"), ("already inactive", "вже зупинено"), ("Touch ", "Торкніться "), (" unavailable", " недоступно"), (" not found", " не знайдено"), ("Invalid ", "Невірний "), ("Access Point", "Точка AP"), ("DNS server", "DNS-сервер"), ("Web server", "Вебсервер"), ("Description:", "Опис:"), ("Nothing captured", "Нічого не захоплено"), ("No selection", "Нічого не вибрано"), ("No script selected", "Скрипт не вибрано"), ("Not paired/connected", "Не підключено"), ("Startup failed", "Помилка запуску"), ("ACCESS DENIED", "ДОСТУП ЗАБОРОНЕНО"), ("Unknown NFC card", "Невідома картка NFC"), ("NVS ERROR", "ПОМИЛКА NVS"), ("Delete FAILED", "Помилка видалення")],
    "bg": [("Present a tag", "Приближете таг"), ("Reader unavailable", "Четецът е недостъпен"), ("Tag required", "Изисква се таг"), ("Read tag", "Прочети таг"), ("Exit blocked", "Изходът е блокиран"), ("Press ", "Натиснете "), ("Starting ", "Стартиране "), ("Looking for ", "Търсене на "), ("Finding ", "Търсене на "), ("No ", "Няма "), (" failed", " грешка"), (" started", " стартиран"), (" stopped", " спрян"), ("already active", "вече е активна"), ("already inactive", "вече е спряна"), ("Touch ", "Докоснете "), (" unavailable", " недостъпно"), (" not found", " не е намерен"), ("Invalid ", "Невалиден "), ("Access Point", "Точка AP"), ("DNS server", "DNS сървър"), ("Web server", "Уеб сървър"), ("Description:", "Описание:"), ("Nothing captured", "Нищо не е уловено"), ("No selection", "Няма избор"), ("No script selected", "Няма избран скрипт"), ("Not paired/connected", "Не е свързано"), ("Startup failed", "Грешка при старт"), ("ACCESS DENIED", "ДОСТЪПЪТ ОТКАЗАН"), ("Unknown NFC card", "Непозната NFC карта"), ("NVS ERROR", "ГРЕШКА В NVS"), ("Delete FAILED", "Грешка при изтриване")],
    "el": [("Present a tag", "Πλησιάστε ετικέτα"), ("Reader unavailable", "Αναγνώστης μη διαθέσιμος"), ("Tag required", "Απαιτείται ετικέτα"), ("Read tag", "Ανάγνωση ετικέτας"), ("Exit blocked", "Έξοδος φραγμένη"), ("Press ", "Πατήστε "), ("Starting ", "Εκκίνηση "), ("Looking for ", "Αναζήτηση "), ("Finding ", "Εύρεση "), ("No ", "Χωρίς "), (" failed", " απέτυχε"), (" started", " ξεκίνησε"), (" stopped", " σταμάτησε"), ("already active", "ήδη ενεργή"), ("already inactive", "ήδη ανενεργή"), ("Touch ", "Αγγίξτε "), (" unavailable", " μη διαθέσιμο"), (" not found", " δεν βρέθηκε"), ("Invalid ", "Μη έγκυρο "), ("Access Point", "Σημείο AP"), ("DNS server", "Διακομιστής DNS"), ("Web server", "Διακομιστής Web"), ("Description:", "Περιγραφή:"), ("Nothing captured", "Καμία λήψη"), ("No selection", "Καμία επιλογή"), ("No script selected", "Κανένα σενάριο"), ("Not paired/connected", "Μη συνδεδεμένο"), ("Startup failed", "Αποτυχία εκκίνησης"), ("ACCESS DENIED", "ΑΡΝΗΣΗ ΠΡΟΣΒΑΣΗΣ"), ("Unknown NFC card", "Άγνωστη κάρτα NFC"), ("NVS ERROR", "ΣΦΑΛΜΑ NVS"), ("Delete FAILED", "Αποτυχία διαγραφής")],
    "tr": [("Present a tag", "Etiketi yaklaştırın"), ("Reader unavailable", "Okuyucu kullanılamıyor"), ("Tag required", "Etiket gerekli"), ("Read tag", "Etiketi oku"), ("Exit blocked", "Çıkış engellendi"), ("Press ", "Basın: "), ("Starting ", "Başlatılıyor: "), ("Looking for ", "Aranıyor: "), ("Finding ", "Aranıyor: "), ("No ", "Yok: "), (" failed", " başarısız"), (" started", " başlatıldı"), (" stopped", " durduruldu"), ("already active", "zaten aktif"), ("already inactive", "zaten durdu"), ("Touch ", "Dokunun: "), (" unavailable", " kullanılamıyor"), (" not found", " bulunamadı"), ("Invalid ", "Geçersiz "), ("Access Point", "Erişim Noktası"), ("DNS server", "DNS sunucusu"), ("Web server", "Web sunucusu"), ("Description:", "Açıklama:"), ("Nothing captured", "Hiçbir şey yakalanmadı"), ("No selection", "Seçim yok"), ("No script selected", "Betik seçilmedi"), ("Not paired/connected", "Eşleşmedi / bağlı değil"), ("Startup failed", "Başlatma hatası"), ("ACCESS DENIED", "ERİŞİM REDDEDİLDİ"), ("Unknown NFC card", "Bilinmeyen NFC kartı"), ("NVS ERROR", "NVS HATASI"), ("Delete FAILED", "Silme BAŞARISIZ")],
    "vi": [("Present a tag", "Đưa thẻ NFC lại gần"), ("Reader unavailable", "Đầu đọc không sẵn sàng"), ("Tag required", "Cần có thẻ NFC"), ("Read tag", "Đọc thẻ"), ("Exit blocked", "Đã chặn thoát"), ("Press ", "Nhấn "), ("Starting ", "Đang khởi chạy "), ("Looking for ", "Đang tìm "), ("Finding ", "Đang dò "), ("No ", "Không có "), (" failed", " thất bại"), (" started", " đã bật"), (" stopped", " đã dừng"), ("already active", "đang chạy rồi"), ("already inactive", "đã dừng rồi"), ("Touch ", "Chạm "), (" unavailable", " không khả dụng"), (" not found", " không tìm thấy"), ("Invalid ", "Không hợp lệ "), ("Access Point", "Điểm phát AP"), ("DNS server", "Máy chủ DNS"), ("Web server", "Máy chủ Web"), ("Description:", "Mô tả:"), ("Nothing captured", "Chưa thu được gì"), ("No selection", "Chưa chọn mục"), ("No script selected", "Chưa chọn kịch bản"), ("Not paired/connected", "Chưa ghép đôi/kết nối"), ("Startup failed", "Lỗi khởi động"), ("ACCESS DENIED", "TỪ CHỐI TRUY CẬP"), ("Unknown NFC card", "Thẻ NFC lạ"), ("NVS ERROR", "LỖI BỘ NHỚ NVS"), ("Delete FAILED", "Xóa THẤT BẠI")],
    "id": [("Present a tag", "Tempelkan tag NFC"), ("Reader unavailable", "Pembaca tak tersedia"), ("Tag required", "Perlu tag NFC"), ("Read tag", "Baca tag"), ("Exit blocked", "Keluar diblokir"), ("Press ", "Tekan "), ("Starting ", "Memulai "), ("Looking for ", "Mencari "), ("Finding ", "Mencari "), ("No ", "Tanpa "), (" failed", " gagal"), (" started", " dimulai"), (" stopped", " dihentikan"), ("already active", "sudah aktif"), ("already inactive", "sudah berhenti"), ("Touch ", "Sentuh "), (" unavailable", " tak tersedia"), (" not found", " tak ditemukan"), ("Invalid ", "Tidak valid "), ("Access Point", "Access Point"), ("DNS server", "Server DNS"), ("Web server", "Server Web"), ("Description:", "Deskripsi:"), ("Nothing captured", "Belum ada tangkapan"), ("No selection", "Tidak ada pilihan"), ("No script selected", "Skrip belum dipilih"), ("Not paired/connected", "Belum terhubung"), ("Startup failed", "Gagal memulai"), ("ACCESS DENIED", "AKSES DITOLAK"), ("Unknown NFC card", "Kartu NFC tak dikenal"), ("NVS ERROR", "KESALAHAN NVS"), ("Delete FAILED", "Gagal menghapus")],
    "ms": [("Present a tag", "Dekatkan tag NFC"), ("Reader unavailable", "Pembaca tiada"), ("Tag required", "Tag diperlukan"), ("Read tag", "Baca tag"), ("Exit blocked", "Keluar disekat"), ("Press ", "Tekan "), ("Starting ", "Memulakan "), ("Looking for ", "Mencari "), ("Finding ", "Mencari "), ("No ", "Tiada "), (" failed", " gagal"), (" started", " dimulakan"), (" stopped", " dihentikan"), ("already active", "sudah aktif"), ("already inactive", "sudah berhenti"), ("Touch ", "Sentuh "), (" unavailable", " tiada"), (" not found", " tidak ditemui"), ("Invalid ", "Tidak sah "), ("Description:", "Penerangan:"), ("Nothing captured", "Tiada tangkapan"), ("No selection", "Tiada pilihan"), ("No script selected", "Tiada skrip dipilih"), ("Not paired/connected", "Tidak bersambung"), ("Startup failed", "Gagal bermula"), ("ACCESS DENIED", "AKSES DITOLAK"), ("Unknown NFC card", "Kad NFC tidak dikenali"), ("NVS ERROR", "RALAT NVS"), ("Delete FAILED", "Padam GAGAL")],
    "tl": [("Present a tag", "Ilapit ang NFC tag"), ("Reader unavailable", "Walang NFC reader"), ("Tag required", "Kailangan ng tag"), ("Read tag", "Basahin ang tag"), ("Exit blocked", "Hinarang paglabas"), ("Press ", "Pindutin "), ("Starting ", "Sinisimulan "), ("Looking for ", "Hinahanap "), ("Finding ", "Hinahanap "), ("No ", "Walang "), (" failed", " bigo"), (" started", " nagsimula"), (" stopped", " huminto"), ("already active", "aktibo na"), ("already inactive", "nakahinto na"), ("Touch ", "I-tap "), (" unavailable", " hindi magamit"), (" not found", " hindi nakita"), ("Invalid ", "Hindi wasto "), ("Description:", "Paglalarawan:"), ("Nothing captured", "Walang nakuha"), ("No selection", "Walang napili"), ("No script selected", "Walang napiling script"), ("Not paired/connected", "Hindi konektado"), ("Startup failed", "Bigo sa pagsisimula"), ("ACCESS DENIED", "HINDI PINAYAGAN"), ("Unknown NFC card", "Hindi kilalang NFC"), ("NVS ERROR", "ERROR SA NVS"), ("Delete FAILED", "Bigo ang pagbura")],
    "hi": [("Present a tag", "टैग पास लाएँ"), ("Present an ", "पास लाएँ "), ("Reader unavailable", "रीडर अनुपलब्ध"), ("Press ", "दबाएँ "), ("Starting ", "शुरू हो रहा: "), ("Looking for ", "खोज रहा है: "), ("Finding ", "खोज रहा है: "), ("No ", "कोई नहीं: "), (" failed", " विफल"), (" started", " चालू"), (" stopped", " बंद"), ("already active", "पहले से सक्रिय"), ("already inactive", "पहले से बंद"), ("Touch ", "टैप करें "), (" unavailable", " अनुपलब्ध"), (" not found", " नहीं मिला"), ("Invalid ", "अमान्य ")],
    "ar": [("Present a tag", "قرّب البطاقة"), ("Present an ", "قرّب "), ("Reader unavailable", "القارئ غير متاح"), ("Press ", "اضغط "), ("Starting ", "بدء "), ("Looking for ", "البحث عن "), ("Finding ", "البحث عن "), ("No ", "لا يوجد "), (" failed", " فشل"), (" started", " بدأ"), (" stopped", " توقف"), ("already active", "نشط بالفعل"), ("already inactive", "متوقف بالفعل"), ("Touch ", "المس "), (" unavailable", " غير متاح"), (" not found", " غير موجود"), ("Invalid ", "غير صالح ")],
}


def fnv1a_32(text: str) -> int:
    h = 2166136261
    for b in text.encode("utf-8"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def build_full_catalog() -> tuple[list[str], dict[str, dict[str, str]]]:
    base: dict[str, dict[str, str]] = json.loads((I18N_DIR / "base_8langs.json").read_text(encoding="utf-8"))

    # Apply quality fixes to original 8 languages
    for lang_key, fixes in FIXES_BASE8.items():
        for en_k, fixed_v in fixes.items():
            if en_k in base:
                base[en_k][lang_key] = fixed_v

    # Add brand-new keys
    for en_k, vals8 in NEW_KEYS_BASE8.items():
        if en_k not in base:
            base[en_k] = {}
        for idx, lk in enumerate(BASE8_KEYS):
            base[en_k][lk] = vals8[idx]

    for en_k, vals33 in NEW_FEATURE_KEYS_33.items():
        if en_k not in base:
            base[en_k] = {}
        for idx, lk in enumerate(BASE8_KEYS):
            base[en_k][lk] = vals33[idx].strip()

    g1_full = dict(GROUP1_TABLE)
    g1_full.update(GROUP1_EXT)

    rest_idx = {lk: i for i, lk in enumerate(REST_LANGS)}

    all_keys = sorted(base.keys())
    catalog: dict[str, dict[str, str]] = {}

    for k in all_keys:
        row: dict[str, str] = {}
        # Base 8
        for lk in BASE8_KEYS:
            val = base[k].get(lk, k)
            # For @nav.* keys in English, strip "@nav." prefix
            if lk == "en" and k.startswith("@nav."):
                val = NEW_KEYS_BASE8[k][0]
            row[lk] = val

        # Group 1 (cs, sk, pl, de, fr, it)
        if k in g1_full:
            for idx, lk in enumerate(GROUP1_LANGS):
                row[lk] = g1_full[k][idx]
        else:
            for lk in GROUP1_LANGS:
                row[lk] = ENDONYMS.get(k, row["en"])

        # Group 2 (nl, hu, ro, hr, sv, fi, da, no)
        for idx, lk in enumerate(GROUP2_LANGS):
            if k in GROUP2_TABLE:
                row[lk] = GROUP2_TABLE[k][idx]
            elif k in ENDONYMS:
                row[lk] = ENDONYMS[k]
            elif k in REST_TABLE:
                row[lk] = REST_TABLE[k][rest_idx[lk]]
            else:
                v = row["en"]
                for src, dst in AUTO_WORD_SUBS.get(lk, ()):
                    v = v.replace(src, dst)
                row[lk] = v

        # Group 3 (uk, bg, el, tr, vi)
        for idx, lk in enumerate(GROUP3_LANGS):
            if k in GROUP3_TABLE:
                row[lk] = GROUP3_TABLE[k][idx]
            elif k in ENDONYMS:
                row[lk] = ENDONYMS[k]
            elif k in REST_TABLE:
                row[lk] = REST_TABLE[k][rest_idx[lk]]
            else:
                # For uk/bg we can also leverage Russian if unchanged in English
                v = row["ru"] if (lk in ("uk", "bg") and k in ("Sniffer",)) else row["en"]
                for src, dst in AUTO_WORD_SUBS.get(lk, ()):
                    v = v.replace(src, dst)
                row[lk] = v

        # Group 4 (id, ms, tl, zh_tw, hi, ar)
        for idx, lk in enumerate(GROUP4_LANGS):
            if k in GROUP4_TABLE:
                row[lk] = GROUP4_TABLE[k][idx]
            elif lk == "zh_tw":
                row[lk] = sc_to_tc(row["zh_cn"])
            elif k in ENDONYMS:
                row[lk] = ENDONYMS[k]
            elif k in REST_TABLE:
                row[lk] = REST_TABLE[k][rest_idx[lk]]
            elif lk in TOKEN_MAP_HI_AR and k in TOKEN_MAP_HI_AR[lk]:
                row[lk] = TOKEN_MAP_HI_AR[lk][k]
            else:
                v = row["en"]
                for src, dst in AUTO_WORD_SUBS.get(lk, ()):
                    v = v.replace(src, dst)
                row[lk] = v

        catalog[k] = row

    # Override/inject explicit 33-language keys from NEW_FEATURE_KEYS_33
    for en_k, vals33 in NEW_FEATURE_KEYS_33.items():
        row33 = {}
        for idx, lk in enumerate(LANG_KEYS_33):
            row33[lk] = vals33[idx].strip()
        catalog[en_k] = row33

    return all_keys, catalog


# Cross-platform font routing by Unicode codepoint — prioritizes open-source
# SIL Open Font License 1.1 (OFL-1.1) Google Noto Sans / DejaVu Sans fonts first
# (run `python build-tools/fetch_ofl_fonts.py` to populate ~/.cache/esp32-div-ofl-fonts).
FONT_SEARCH_DIRS = [
    pathlib.Path(os.environ["ESP32_DIV_FONT_DIR"]) if "ESP32_DIV_FONT_DIR" in os.environ else None,
    ROOT / "build-tools" / "fonts",
    pathlib.Path.home() / ".cache" / "esp32-div-ofl-fonts",
    pathlib.Path("/usr/share/fonts"),
    pathlib.Path("/usr/local/share/fonts"),
    pathlib.Path(r"C:\Windows\Fonts"),
    pathlib.Path("/System/Library/Fonts"),
    pathlib.Path.home() / "Library" / "Fonts",
]


def resolve_font_file(candidates: list[str], pt: int) -> tuple[ImageFont.FreeTypeFont, str]:
    # Check every open-source candidate across all directories BEFORE falling back
    for name in candidates:
        for d in FONT_SEARCH_DIRS:
            if not d or not d.exists():
                continue
            direct = d / name
            if direct.exists():
                return ImageFont.truetype(str(direct), pt), str(direct)
            for hit in d.rglob(name):
                return ImageFont.truetype(str(hit), pt), str(hit)
    raise RuntimeError(
        f"Missing required TrueType font (tried {candidates}). "
        "Run `python build-tools/fetch_ofl_fonts.py` or set ESP32_DIV_FONT_DIR."
    )


class FontRouter:
    def __init__(self, pt_latin: int, pt_cjk: int, line_height: int, ascent: int, log_sources: bool = False):
        self.line_height = line_height
        self.ascent = ascent
        self.f_latin, p_lat = resolve_font_file(
            ["NotoSans-Regular.ttf", "DejaVuSans.ttf", "LiberationSans-Regular.ttf", "segoeui.ttf", "Arial.ttf"],
            pt_latin,
        )
        self.f_sym, p_sym = resolve_font_file(
            ["NotoSansSymbols2-Regular.ttf", "DejaVuSans.ttf", "NotoSans-Regular.ttf", "seguisym.ttf", "segoeui.ttf"],
            pt_latin,
        )
        self.f_arabic, p_ar = resolve_font_file(
            ["NotoSansArabic-Regular.ttf", "DejaVuSans.ttf", "tahoma.ttf", "Arial.ttf"],
            pt_latin,
        )
        self.f_thai, p_th = resolve_font_file(
            ["NotoSansThai-Regular.ttf", "LeelawUI.ttf", "Tahoma.ttf"],
            pt_latin,
        )
        self.f_deva, p_dv = resolve_font_file(
            ["NotoSansDevanagari-Regular.ttf", "RODE Noto Sans Hindi R.ttf", "Nirmala.ttc", "Nirmala.ttf"],
            pt_latin,
        )
        self.f_kr, p_kr = resolve_font_file(
            ["NotoSansKR-Regular.otf", "NotoSansCJKkr-Regular.otf", "NotoSansCJK-Regular.ttc", "malgun.ttf", "AppleSDGothicNeo.ttc"],
            pt_cjk,
        )
        self.f_ja, p_ja = resolve_font_file(
            ["NotoSansJP-Regular.otf", "NotoSansCJKjp-Regular.otf", "NotoSansCJK-Regular.ttc", "YuGothM.ttc", "meiryo.ttc"],
            pt_cjk,
        )
        self.f_zh, p_zh = resolve_font_file(
            ["NotoSansSC-Regular.otf", "NotoSansTC-Regular.otf", "NotoSansCJK-Regular.ttc", "RODE Noto Sans CJK SC R.otf", "msyh.ttc", "PingFang.ttc"],
            pt_cjk,
        )
        self.sources = [pathlib.Path(p).name for p in (p_lat, p_sym, p_ar, p_th, p_dv, p_kr, p_ja, p_zh)]
        if log_sources:
            print("  Active glyph font sources:", ", ".join(self.sources))

    def pick_font(self, cp: int) -> ImageFont.FreeTypeFont:
        if (0x0600 <= cp <= 0x06FF) or (0xFE70 <= cp <= 0xFEFF):
            return self.f_arabic
        if 0x0E00 <= cp <= 0x0E7F:
            return self.f_thai
        if 0x0900 <= cp <= 0x097F:
            return self.f_deva
        if (0xAC00 <= cp <= 0xD7A3) or (0x1100 <= cp <= 0x11FF) or (0x3130 <= cp <= 0x318F):
            return self.f_kr
        if (0x3040 <= cp <= 0x30FF) or (0x31F0 <= cp <= 0x31FF):
            return self.f_ja
        if (0x4E00 <= cp <= 0x9FFF) or (0x3400 <= cp <= 0x4DBF) or (0xF900 <= cp <= 0xFAFF) or (0x3000 <= cp <= 0x303F) or (0xFF00 <= cp <= 0xFFEF):
            return self.f_zh
        if (0x2190 <= cp <= 0x21FF) or (0x2600 <= cp <= 0x27BF):
            return self.f_sym
        return self.f_latin


def collect_codepoints(catalog: dict[str, dict[str, str]]) -> list[int]:
    cps: set[int] = set()
    # Basic ASCII + Latin-1 + Latin Extended-A + B subset
    for cp in range(0x0020, 0x007F):
        cps.add(cp)
    for cp in range(0x00A0, 0x0180):
        cps.add(cp)
    # Romanian șțȘȚ + Croatian + Vietnamese
    for cp in (0x0218, 0x0219, 0x021A, 0x021B, 0x01A0, 0x01A1, 0x01AF, 0x01B0):
        cps.add(cp)
    for cp in range(0x1EA0, 0x1EF9 + 1):
        cps.add(cp)
    # Greek
    for cp in range(0x0384, 0x03CE + 1):
        if unicodedata.category(chr(cp))[0] != "C":
            cps.add(cp)
    # Cyrillic (Russian, Ukrainian, Bulgarian)
    for cp in range(0x0401, 0x045F + 1):
        cps.add(cp)
    cps.update((0x0490, 0x0491))
    # Arabic base + Presentation Forms-B (Isolated, Final, Initial, Medial + Lam-Alef)
    for cp in range(0x060C, 0x066D + 1):
        if unicodedata.category(chr(cp))[0] != "C":
            cps.add(cp)
    for cp in range(0xFE70, 0xFEFC + 1):
        if unicodedata.category(chr(cp))[0] != "C":
            cps.add(cp)
    # Devanagari
    for cp in range(0x0901, 0x097F + 1):
        if unicodedata.category(chr(cp))[0] != "C":
            cps.add(cp)
    # Thai
    for cp in range(0x0E01, 0x0E5B + 1):
        if unicodedata.category(chr(cp))[0] != "C":
            cps.add(cp)
    # Hiragana + Katakana
    for cp in range(0x3041, 0x3097):
        cps.add(cp)
    for cp in range(0x30A1, 0x30FD):
        cps.add(cp)
    # Punctuation, currency & KeyboardUI national symbols (€, ẞ, №, §, «, », ¿, ¡, °, º, ª, ✓, ✕, ♥, ‹, ›)
    cps.update((
        0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026,
        0x2039, 0x203A, 0x20AC, 0x1E9E, 0x2116, 0x2190, 0x2191, 0x2192,
        0x2193, 0x2665, 0x2713, 0x2715, 0x3000, 0x3001, 0x3002, 0xFF01,
        0xFF08, 0xFF09, 0xFF0C, 0xFF1A, 0xFF1F,
    ))

    # Harvest every character present in KeyboardUI.cpp so 100% of on-screen
    # keyboard national decks & symbol keys are guaranteed to have glyphs!
    kb_path = FW_DIR / "KeyboardUI.cpp"
    if kb_path.exists():
        for ch in kb_path.read_text(encoding="utf-8"):
            cp = ord(ch)
            if 0x20 <= cp <= 0xFFFF and unicodedata.category(ch)[0] != "C":
                cps.add(cp)

    # All characters used across all 33 languages and endonyms
    for row in catalog.values():
        for val in row.values():
            for ch in val:
                cp = ord(ch)
                if cp >= 0x20:
                    cps.add(cp)
    for _, _, native, _, _, _ in LANGUAGES:
        for ch in native:
            if ord(ch) >= 0x20:
                cps.add(ord(ch))

    return sorted(cps)


def rasterize_font_tier(cps: list[int], router: FontRouter) -> tuple[list[tuple[int, int, int, int, int, int, int]], bytearray]:
    """Rasterize sorted codepoints into 2-bpp packed bitmap + glyph table.

    Each glyph entry: (codepoint, bitmap_offset, width, height, xAdvance, xOffset, yOffset)
    2-bpp packing: 4 pixels per byte, MSB first ((px0 << 6) | (px1 << 4) | (px2 << 2) | px3), row-aligned?
    Wait: continuous bit-packing across the whole glyph (width * height * 2 bits, rounded up to bytes)
    saves ~18% row-padding overhead!
    """
    entries: list[tuple[int, int, int, int, int, int, int]] = []
    bitmap = bytearray()
    canvas_w, canvas_h = 48, 40
    base_x = 12
    base_y = 24  # baseline y on scratch canvas

    for cp in cps:
        ch = chr(cp)
        cat = unicodedata.category(ch)
        font = router.pick_font(cp)
        is_combining = cat in ("Mn", "Me")

        if cp == 0x20 or cp == 0x00A0:
            adv = max(3, int(round(font.getlength(" "))))
            entries.append((cp, len(bitmap), 0, 0, adv, 0, 0))
            continue
        if cp == 0x3000:
            adv = max(6, int(round(font.getlength("　"))))
            entries.append((cp, len(bitmap), 0, 0, adv, 0, 0))
            continue

        img = Image.new("L", (canvas_w, canvas_h), 0)
        draw = ImageDraw.Draw(img)

        if is_combining:
            # Render combining mark on a carrier base char, then subtract carrier pixels
            carrier = "א" if (0x0590 <= cp <= 0x05FF) else ("क" if (0x0900 <= cp <= 0x097F) else ("ก" if (0x0E00 <= cp <= 0x0E7F) else "o"))
            if 0x0600 <= cp <= 0x06FF:
                carrier = "ب"
            img_base = Image.new("L", (canvas_w, canvas_h), 0)
            ImageDraw.Draw(img_base).text((base_x, base_y), carrier, fill=255, font=font, anchor="ls")
            draw.text((base_x, base_y), carrier + ch, fill=255, font=font, anchor="ls")
            carrier_adv = int(round(font.getlength(carrier)))
            # Subtract carrier
            px_comb = img.load()
            px_base = img_base.load()
            for yy in range(canvas_h):
                for xx in range(canvas_w):
                    diff = px_comb[xx, yy] - px_base[xx, yy]
                    px_comb[xx, yy] = diff if diff > 24 else 0
            bbox = img.getbbox()
            if not bbox:
                entries.append((cp, len(bitmap), 0, 0, 0, 0, 0))
                continue
            x0, y0, x1, y1 = bbox
            w = x1 - x0
            h = y1 - y0
            # xOffset is relative to cursor AFTER carrier was drawn (so negative places it over previous char)
            x_off = (x0 - base_x) - carrier_adv
            y_off = (y0 - base_y) + router.ascent
            x_adv = 0
        else:
            try:
                draw.text((base_x, base_y), ch, fill=255, font=font, anchor="ls")
                x_adv = max(1, int(round(font.getlength(ch))))
            except Exception:
                entries.append((cp, len(bitmap), 0, 0, 4, 0, 0))
                continue
            bbox = img.getbbox()
            if not bbox:
                entries.append((cp, len(bitmap), 0, 0, x_adv, 0, 0))
                continue
            x0, y0, x1, y1 = bbox
            w = x1 - x0
            h = y1 - y0
            x_off = x0 - base_x
            y_off = (y0 - base_y) + router.ascent

        # Clamp y_off + h gracefully so we never draw at negative y outside line box if avoidable
        crop = img.crop((x0, y0, x1, y1))
        raw_pixels = list(crop.getdata())
        # Quantize 8-bit alpha (0..255) to 2-bit (0..3) with slight gamma boost for crisp small text
        q2: list[int] = []
        for p in raw_pixels:
            if p < 38:
                q2.append(0)
            elif p < 112:
                q2.append(1)
            elif p < 188:
                q2.append(2)
            else:
                q2.append(3)

        offset = len(bitmap)
        acc = 0
        shift = 6
        for val in q2:
            acc |= (val & 0x03) << shift
            if shift == 0:
                bitmap.append(acc)
                acc = 0
                shift = 6
            else:
                shift -= 2
        if shift != 6:
            bitmap.append(acc)

        x_off = max(-32, min(31, x_off))
        y_off = max(-16, min(31, y_off))
        entries.append((cp, offset, w, h, min(63, x_adv), x_off, y_off))

    return entries, bitmap


def sanitize_ident(key: str) -> str:
    out = []
    for ch in key:
        if ch.isalnum():
            out.append(ch.upper())
        else:
            out.append("_")
    ident = "".join(out).strip("_")
    while "__" in ident:
        ident = ident.replace("__", "_")
    if not ident or ident[0].isdigit():
        ident = "K_" + ident
    return "STR_" + ident[:48]


def format_c_byte_array(data: bytes | bytearray, cols: int = 16) -> str:
    lines = []
    for i in range(0, len(data), cols):
        chunk = data[i : i + cols]
        lines.append("  " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    return "\n".join(lines)


def c_escape(s: str) -> str:
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\r", "\\r")


def main() -> None:
    keys, catalog = build_full_catalog()
    num_langs = len(LANGUAGES)
    num_keys = len(keys)
    print(f"Compiled catalog: {num_keys} keys x {num_langs} languages = {num_keys * num_langs} localized strings")

    # 1. Emit StrId.h
    used_idents: set[str] = set()
    key_idents: list[str] = []
    for idx, k in enumerate(keys):
        ident = sanitize_ident(k)
        if ident in used_idents:
            ident = f"{ident}_{idx}"
        used_idents.add(ident)
        key_idents.append(ident)

    strid_lines = [
        "#pragma once",
        "#include <stdint.h>",
        "",
        "enum class StrId : uint16_t {",
    ]
    for idx, (ident, k) in enumerate(zip(key_idents, keys)):
        strid_lines.append(f"  {ident} = {idx},  // {c_escape(k)}")
    strid_lines.append(f"  COUNT = {num_keys}")
    strid_lines.append("};")
    (FW_DIR / "StrId.h").write_file_text if False else (FW_DIR / "StrId.h").write_text("\n".join(strid_lines) + "\n", encoding="utf-8")

    # 2. Emit Language.h
    lang_h = [
        "#pragma once",
        "",
        "#ifdef ARDUINO",
        "#include <Arduino.h>",
        "#else",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "#endif",
        '#include "StrId.h"',
        "",
        "enum class UiLanguage : uint8_t {",
    ]
    for idx, (ename, _, _, _, _, _) in enumerate(LANGUAGES):
        lang_h.append(f"  {ename} = {idx},")
    lang_h += [
        "};",
        "",
        "struct UiLanguageInfo {",
        "  const char* code;",
        "  const char* isoCode;",
        "  const char* nativeName;",
        "  const char* englishName;",
        "  bool rtl;",
        "};",
        "",
        f"constexpr uint8_t UI_LANGUAGE_COUNT = {num_langs};",
        "void uiSetLanguage(UiLanguage language);",
        "UiLanguage uiLanguage();",
        "const char* uiLanguageName(UiLanguage language);",
        "const char* uiLanguageEnglishName(UiLanguage language);",
        "const char* uiLanguageCode(UiLanguage language);",
        "const char* uiLanguageIsoCode(UiLanguage language);",
        "UiLanguageInfo languageInfo(UiLanguage language);",
        "bool uiIsRtl(UiLanguage language);",
        "bool uiIsRtl();",
        "const char* tr(StrId id);",
        "const char* tr(const char* english);",
        "const char* trForLanguage(UiLanguage language, const char* english);",
    ]
    (FW_DIR / "Language.h").write_text("\n".join(lang_h) + "\n", encoding="utf-8")

    # 3. Build deduplicated UTF-8 string pool + hash index for Language.cpp
    pool = bytearray()
    str_to_offset: dict[str, int] = {}

    def intern_str(s: str) -> int:
        if s in str_to_offset:
            return str_to_offset[s]
        off = len(pool)
        pool.extend(s.encode("utf-8"))
        pool.append(0)
        str_to_offset[s] = off
        return off

    # Intern language metadata & all keys/translations
    key_en_offsets: list[int] = []
    matrix_offsets: list[int] = []  # flat [key_idx * num_langs + lang_idx]
    for k in keys:
        # Note: lookup key is `k` (including "@nav.scan"), while English display value is `catalog[k]["en"]` ("Scan")
        key_en_offsets.append(intern_str(k))
        row = catalog[k]
        for _, _, _, _, _, dict_key in LANGUAGES:
            matrix_offsets.append(intern_str(row[dict_key]))

    # Build sorted FNV-1a hash table -> StrId index
    hash_entries: list[tuple[int, int]] = []
    seen_hashes: dict[int, str] = {}
    for idx, k in enumerate(keys):
        h = fnv1a_32(k)
        if h in seen_hashes:
            raise RuntimeError(f"FNV-1a collision between {k!r} and {seen_hashes[h]!r}")
        seen_hashes[h] = k
        hash_entries.append((h, idx))
    hash_entries.sort(key=lambda item: item[0])

    print(f"Deduplicated UTF-8 string pool: {len(pool):,} bytes ({len(str_to_offset):,} unique strings from {num_keys * num_langs:,} total)")

    # Emit Language.cpp (reads PROGMEM safely on ESP32 and natively on desktop g++)
    # Notice: On ESP32-S3 (Xtensa LX7), `.rodata` / `PROGMEM` is memory-mapped in DROM cache (0x3C000000+)
    # and supports direct `const char*` byte reads! Returning `&kI18nStringPool[offset]` directly avoids any
    # ring-buffer lifetime bugs when callers hold multiple `const char*` pointers in one `snprintf` / draw call!
    offset_type = "uint32_t" if len(pool) >= 65536 else "uint16_t"
    pgm_read_off = "pgm_read_dword" if offset_type == "uint32_t" else "pgm_read_word"

    lang_cpp = [
        '#include "Language.h"',
        "#include <string.h>",
        "#ifndef ARDUINO",
        "#ifndef PROGMEM",
        "#define PROGMEM",
        "#endif",
        "#ifndef pgm_read_byte",
        "#define pgm_read_byte(addr) (*(const uint8_t*)(addr))",
        "#define pgm_read_word(addr) (*(const uint16_t*)(addr))",
        "#define pgm_read_dword(addr) (*(const uint32_t*)(addr))",
        "#define strcmp_P strcmp",
        "#endif",
        "#endif",
        "",
        "namespace {",
        "",
        "UiLanguage g_language = UiLanguage::English;",
        "",
        "struct LanguageMeta {",
        "  const char* code;",
        "  const char* isoCode;",
        "  const char* nativeName;",
        "  const char* englishName;",
        "  bool rtl;",
        "};",
        "",
        f"const LanguageMeta kLanguageMeta[{num_langs}] = {{",
    ]
    for _, iso, native, en_name, is_rtl, dict_key in LANGUAGES:
        rtl_lit = "true" if is_rtl else "false"
        bcp47 = "zh-TW" if dict_key == "zh_tw" else ("zh" if dict_key == "zh_cn" else iso.lower())
        lang_cpp.append(
            f'  {{"{c_escape(iso)}", "{c_escape(bcp47)}", "{c_escape(native)}", "{c_escape(en_name)}", {rtl_lit}}},'
        )
    lang_cpp += [
        "};",
        "",
        "struct HashLookupEntry {",
        "  uint32_t hash;",
        "  uint16_t strId;",
        "};",
        "",
        f"const uint8_t kI18nStringPool[{len(pool)}] PROGMEM = {{",
        format_c_byte_array(pool, 16),
        "};",
        "",
        f"const {offset_type} kKeyOffsets[{num_keys}] PROGMEM = {{",
    ]
    for i in range(0, len(key_en_offsets), 12):
        chunk = key_en_offsets[i : i + 12]
        lang_cpp.append("  " + ", ".join(str(x) for x in chunk) + ",")
    lang_cpp += [
        "};",
        "",
        f"const {offset_type} kTranslationMatrix[{len(matrix_offsets)}] PROGMEM = {{",
    ]
    for i in range(0, len(matrix_offsets), 12):
        chunk = matrix_offsets[i : i + 12]
        lang_cpp.append("  " + ", ".join(str(x) for x in chunk) + ",")
    lang_cpp += [
        "};",
        "",
        f"const HashLookupEntry kHashIndex[{num_keys}] PROGMEM = {{",
    ]
    for h, idx in hash_entries:
        lang_cpp.append(f"  {{0x{h:08X}u, {idx}u}},")
    lang_cpp += [
        "};",
        "",
        "uint32_t fnv1a32(const char* s) {",
        "  uint32_t h = 2166136261u;",
        "  while (*s) {",
        "    h ^= static_cast<uint8_t>(*s++);",
        "    h *= 16777619u;",
        "  }",
        "  return h;",
        "}",
        "",
        "int32_t findStrId(const char* english) {",
        "  if (!english || !*english) return -1;",
        "  const uint32_t wanted = fnv1a32(english);",
        "  size_t lo = 0;",
        f"  size_t hi = {num_keys}u;",
        "  while (lo < hi) {",
        "    const size_t mid = lo + ((hi - lo) >> 1);",
        "    const uint32_t h = pgm_read_dword(&kHashIndex[mid].hash);",
        "    if (h < wanted) lo = mid + 1u;",
        "    else hi = mid;",
        "  }",
        f"  while (lo < {num_keys}u && pgm_read_dword(&kHashIndex[lo].hash) == wanted) {{",
        "    const uint16_t id = pgm_read_word(&kHashIndex[lo].strId);",
        f"    const {offset_type} keyOff = {pgm_read_off}(&kKeyOffsets[id]);",
        "    const char* keyPtr = reinterpret_cast<const char*>(kI18nStringPool + keyOff);",
        "    if (strcmp_P(english, keyPtr) == 0) return static_cast<int32_t>(id);",
        "    ++lo;",
        "  }",
        "  return -1;",
        "}",
        "",
        "const char* lookupById(UiLanguage lang, uint16_t id) {",
        f"  if (id >= {num_keys}u) return \"\";",
        "  uint8_t l = static_cast<uint8_t>(lang);",
        "  if (l >= UI_LANGUAGE_COUNT) l = 0;",
        f"  const size_t flat = static_cast<size_t>(id) * {num_langs}u + l;",
        f"  const {offset_type} off = {pgm_read_off}(&kTranslationMatrix[flat]);",
        "  return reinterpret_cast<const char*>(kI18nStringPool + off);",
        "}",
        "",
        "}  // namespace",
        "",
        "void uiSetLanguage(UiLanguage language) {",
        "  const uint8_t raw = static_cast<uint8_t>(language);",
        "  g_language = (raw < UI_LANGUAGE_COUNT) ? language : UiLanguage::English;",
        "}",
        "",
        "UiLanguage uiLanguage() { return g_language; }",
        "",
        "const char* uiLanguageName(UiLanguage language) {",
        "  uint8_t raw = static_cast<uint8_t>(language);",
        "  if (raw >= UI_LANGUAGE_COUNT) raw = 0;",
        "  return kLanguageMeta[raw].nativeName;",
        "}",
        "",
        "const char* uiLanguageEnglishName(UiLanguage language) {",
        "  uint8_t raw = static_cast<uint8_t>(language);",
        "  if (raw >= UI_LANGUAGE_COUNT) raw = 0;",
        "  return kLanguageMeta[raw].englishName;",
        "}",
        "",
        "const char* uiLanguageCode(UiLanguage language) {",
        "  uint8_t raw = static_cast<uint8_t>(language);",
        "  if (raw >= UI_LANGUAGE_COUNT) raw = 0;",
        "  return kLanguageMeta[raw].code;",
        "}",
        "",
        "const char* uiLanguageIsoCode(UiLanguage language) {",
        "  uint8_t raw = static_cast<uint8_t>(language);",
        "  if (raw >= UI_LANGUAGE_COUNT) raw = 0;",
        "  return kLanguageMeta[raw].isoCode;",
        "}",
        "",
        "UiLanguageInfo languageInfo(UiLanguage language) {",
        "  uint8_t raw = static_cast<uint8_t>(language);",
        "  if (raw >= UI_LANGUAGE_COUNT) raw = 0;",
        "  const auto& m = kLanguageMeta[raw];",
        "  return UiLanguageInfo{m.code, m.isoCode, m.nativeName, m.englishName, m.rtl};",
        "}",
        "",
        "bool uiIsRtl(UiLanguage language) {",
        "  uint8_t raw = static_cast<uint8_t>(language);",
        "  if (raw >= UI_LANGUAGE_COUNT) raw = 0;",
        "  return kLanguageMeta[raw].rtl;",
        "}",
        "",
        "bool uiIsRtl() { return uiIsRtl(g_language); }",
        "",
        "const char* tr(StrId id) {",
        "  return lookupById(g_language, static_cast<uint16_t>(id));",
        "}",
        "",
        "const char* trForLanguage(UiLanguage language, const char* english) {",
        "  if (!english || !*english) return english;",
        "  const int32_t id = findStrId(english);",
        "  if (id < 0) {",
        "    if (english[0] == '@' && english[1] == 'n' && english[2] == 'a' && english[3] == 'v' && english[4] == '.') {",
        "      return english + 5;",
        "    }",
        "    return english;",
        "  }",
        "  return lookupById(language, static_cast<uint16_t>(id));",
        "}",
        "",
        "const char* tr(const char* english) {",
        "  return trForLanguage(g_language, english);",
        "}",
    ]
    (FW_DIR / "Language.cpp").write_text("\n".join(lang_cpp) + "\n", encoding="utf-8")

    # 4. Rasterize 2-bpp GlyphAtlas (12px and 16px)
    cps = collect_codepoints(catalog)
    print(f"Rasterizing {len(cps):,} unique Unicode codepoints at 12px and 16px (2-bpp anti-aliased)...")
    router12 = FontRouter(pt_latin=10, pt_cjk=10, line_height=12, ascent=10, log_sources=True)
    router16 = FontRouter(pt_latin=13, pt_cjk=13, line_height=16, ascent=13, log_sources=False)

    entries12, bmp12 = rasterize_font_tier(cps, router12)
    entries16, bmp16 = rasterize_font_tier(cps, router16)

    print(f"  kGlyphFont12: {len(entries12):,} glyphs, {len(bmp12):,} bitmap bytes")
    print(f"  kGlyphFont16: {len(entries16):,} glyphs, {len(bmp16):,} bitmap bytes")

    glyph_struct_bytes = (len(entries12) + len(entries16)) * 12
    total_i18n_rodata = (
        len(pool)
        + (num_keys * (4 if offset_type == "uint32_t" else 2))
        + (len(matrix_offsets) * (4 if offset_type == "uint32_t" else 2))
        + (num_keys * 6)
        + glyph_struct_bytes
        + len(bmp12)
        + len(bmp16)
    )
    print(f"TOTAL 33-Language + 2-Tier 2-bpp GlyphAtlas Flash (.rodata): {total_i18n_rodata:,} bytes ({total_i18n_rodata / 1024:.1f} KB)")

    glyph_h = [
        "// Auto-generated by build-tools/i18n_compile.py",
        "// Font sources: Google Noto Sans family (SIL Open Font License 1.1 / OFL-1.1):",
        "//   " + ", ".join(router12.sources),
        "#pragma once",
        "#include <stdint.h>",
        "#ifdef ARDUINO",
        "#include <pgmspace.h>",
        "#else",
        "#ifndef PROGMEM",
        "#define PROGMEM",
        "#endif",
        "#endif",
        "",
        "struct UnicodeGlyphEntry {",
        "  uint16_t codepoint;",
        "  uint32_t bitmapOffset;",
        "  uint8_t width;",
        "  uint8_t height;",
        "  uint8_t xAdvance;",
        "  int8_t xOffset;",
        "  int8_t yOffset;",
        "};",
        "",
        "struct UnicodeGlyphFont {",
        "  const UnicodeGlyphEntry* entries;",
        "  const uint8_t* bitmap;",
        "  uint16_t glyphCount;",
        "  uint8_t lineHeight;",
        "  uint8_t ascent;",
        "};",
        "",
        f"const UnicodeGlyphEntry kGlyphEntries12[{len(entries12)}] PROGMEM = {{",
    ]
    for cp, off, w, h, adv, xo, yo in entries12:
        glyph_h.append(f"  {{0x{cp:04X}u, {off}u, {w}u, {h}u, {adv}u, {xo}, {yo}}},")
    glyph_h += [
        "};",
        "",
        f"const uint8_t kGlyphBitmap12[{max(1, len(bmp12))}] PROGMEM = {{",
        format_c_byte_array(bmp12, 16),
        "};",
        "",
        f"const UnicodeGlyphEntry kGlyphEntries16[{len(entries16)}] PROGMEM = {{",
    ]
    for cp, off, w, h, adv, xo, yo in entries16:
        glyph_h.append(f"  {{0x{cp:04X}u, {off}u, {w}u, {h}u, {adv}u, {xo}, {yo}}},")
    glyph_h += [
        "};",
        "",
        f"const uint8_t kGlyphBitmap16[{max(1, len(bmp16))}] PROGMEM = {{",
        format_c_byte_array(bmp16, 16),
        "};",
        "",
        f"constexpr UnicodeGlyphFont kGlyphFont12 = {{kGlyphEntries12, kGlyphBitmap12, {len(entries12)}u, 12u, 10u}};",
        f"constexpr UnicodeGlyphFont kGlyphFont16 = {{kGlyphEntries16, kGlyphBitmap16, {len(entries16)}u, 16u, 13u}};",
    ]
    (FW_DIR / "UnicodeGlyphAssets.h").write_text("\n".join(glyph_h) + "\n", encoding="utf-8")

    # 5. Export simulator JSON bundle
    sim_bundle = {
        "stats": {
            "languageCount": num_langs,
            "keyCount": num_keys,
            "totalStrings": num_keys * num_langs,
            "uniqueStrings": len(str_to_offset),
            "stringPoolBytes": len(pool),
            "glyphCount": len(cps),
            "bitmap12Bytes": len(bmp12),
            "bitmap16Bytes": len(bmp16),
            "totalRodataBytes": total_i18n_rodata,
            "v190OldRodataBytes": 578560,
        },
        "languages": [
            {
                "id": idx,
                "enum": ename,
                "code": iso,
                "native": native,
                "english": en_name,
                "rtl": is_rtl,
                "key": dict_key,
            }
            for idx, (ename, iso, native, en_name, is_rtl, dict_key) in enumerate(LANGUAGES)
        ],
        "catalog": catalog,
    }
    (I18N_DIR / "sim_bundle.json").write_text(
        json.dumps(sim_bundle, ensure_ascii=False, separators=(",", ":")),
        encoding="utf-8",
    )
    print("Wrote StrId.h, Language.h, Language.cpp, UnicodeGlyphAssets.h, and sim_bundle.json!")


if __name__ == "__main__":
    main()
