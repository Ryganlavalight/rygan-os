// What time it is somewhere else, and when the clocks change there. QuickJS only knows 33 places, so this has all of them.
#include <time.h>
#include "engine.h"

// QuickJS's own places get other names here, and the ones below take theirs. Its list of all names is fine. With that, this file has
// all that's in theirs, so the linker leaves theirs out.
#define ti_tz_zone_count  few_count
#define ti_tz_zone_data   few_places
#define ti_tz_alias_count few_other_names
#define ti_tz_aliases     other_names
#include "temporal/tzdata_generated.c"
#undef ti_tz_zone_count
#undef ti_tz_zone_data
#undef ti_tz_alias_count
#undef ti_tz_aliases

// From the time zone database, version 2026f, which belongs to everybody: https://www.iana.org/time-zones
// shortcut: these are today's rules, and they count for every year. Add the old ones when a page needs to be exact about those
static const struct rules {
    int16_t ahead, summer;                              // minutes ahead of UTC, and how many more in summer
    struct change { int16_t month, week, day, minute; } start, end;  // week 5 is the last one, and day 0 is Sunday
    const char *places;
} rules[] = {
    { -720, 0, { 0 }, { 0 },
      "Etc/GMT+12\0" },
    { -660, 0, { 0 }, { 0 },
      "Etc/GMT+11\0Pacific/Midway\0Pacific/Niue\0Pacific/Pago_Pago\0Pacific/Samoa\0US/Samoa\0" },
    { -600, 0, { 0 }, { 0 },
      "Etc/GMT+10\0HST\0Pacific/Honolulu\0Pacific/Johnston\0Pacific/Rarotonga\0Pacific/Tahiti\0US/Hawaii\0" },
    { -600, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Adak\0America/Atka\0US/Aleutian\0" },
    { -570, 0, { 0 }, { 0 },
      "Pacific/Marquesas\0" },
    { -540, 0, { 0 }, { 0 },
      "Etc/GMT+9\0Pacific/Gambier\0" },
    { -540, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Anchorage\0America/Juneau\0America/Metlakatla\0America/Nome\0America/Sitka\0America/Yakutat\0"
      "US/Alaska\0" },
    { -480, 0, { 0 }, { 0 },
      "Etc/GMT+8\0Pacific/Pitcairn\0" },
    { -480, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Ensenada\0America/Los_Angeles\0America/Santa_Isabel\0America/Tijuana\0Mexico/BajaNorte\0PST8PDT\0"
      "US/Pacific\0" },
    { -420, 0, { 0 }, { 0 },
      "America/Creston\0America/Dawson\0America/Dawson_Creek\0America/Fort_Nelson\0America/Hermosillo\0"
      "America/Mazatlan\0America/Phoenix\0America/Vancouver\0America/Whitehorse\0Canada/Pacific\0Canada/Yukon\0"
      "Etc/GMT+7\0MST\0Mexico/BajaSur\0US/Arizona\0" },
    { -420, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Boise\0America/Cambridge_Bay\0America/Ciudad_Juarez\0America/Denver\0America/Shiprock\0MST7MDT\0"
      "Navajo\0US/Mountain\0" },
    { -360, 0, { 0 }, { 0 },
      "America/Bahia_Banderas\0America/Belize\0America/Chihuahua\0America/Costa_Rica\0America/Edmonton\0"
      "America/El_Salvador\0America/Guatemala\0America/Inuvik\0America/Managua\0America/Merida\0America/Mexico_City\0"
      "America/Monterrey\0America/Regina\0America/Swift_Current\0America/Tegucigalpa\0America/Yellowknife\0"
      "Canada/Mountain\0Canada/Saskatchewan\0Etc/GMT+6\0Mexico/General\0Pacific/Galapagos\0" },
    { -360, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Chicago\0America/Indiana/Knox\0America/Indiana/Tell_City\0America/Knox_IN\0America/Matamoros\0"
      "America/Menominee\0America/North_Dakota/Beulah\0America/North_Dakota/Center\0America/North_Dakota/New_Salem\0"
      "America/Ojinaga\0America/Rankin_Inlet\0America/Resolute\0CST6CDT\0US/Central\0US/Indiana-Starke\0" },
    { -360, 60, { 9, 1, 6, 1320 }, { 4, 1, 6, 1320 },
      "Chile/EasterIsland\0Pacific/Easter\0" },
    { -300, 0, { 0 }, { 0 },
      "America/Atikokan\0America/Bogota\0America/Cancun\0America/Cayman\0America/Coral_Harbour\0America/Eirunepe\0"
      "America/Guayaquil\0America/Jamaica\0America/Lima\0America/Panama\0America/Porto_Acre\0America/Rainy_River\0"
      "America/Rio_Branco\0America/Winnipeg\0Brazil/Acre\0Canada/Central\0EST\0Etc/GMT+5\0Jamaica\0" },
    { -300, 60, { 3, 2, 0, 0 }, { 11, 1, 0, 60 },
      "America/Havana\0Cuba\0" },
    { -300, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Detroit\0America/Fort_Wayne\0America/Grand_Turk\0America/Indiana/Indianapolis\0"
      "America/Indiana/Marengo\0America/Indiana/Petersburg\0America/Indiana/Vevay\0America/Indiana/Vincennes\0"
      "America/Indiana/Winamac\0America/Indianapolis\0America/Iqaluit\0America/Kentucky/Louisville\0"
      "America/Kentucky/Monticello\0America/Louisville\0America/Montreal\0America/Nassau\0America/New_York\0"
      "America/Nipigon\0America/Pangnirtung\0America/Port-au-Prince\0America/Thunder_Bay\0America/Toronto\0"
      "Canada/Eastern\0EST5EDT\0US/East-Indiana\0US/Eastern\0US/Michigan\0" },
    { -240, 0, { 0 }, { 0 },
      "America/Anguilla\0America/Antigua\0America/Aruba\0America/Barbados\0America/Blanc-Sablon\0America/Boa_Vista\0"
      "America/Campo_Grande\0America/Caracas\0America/Cuiaba\0America/Curacao\0America/Dominica\0America/Grenada\0"
      "America/Guadeloupe\0America/Guyana\0America/Kralendijk\0America/La_Paz\0America/Lower_Princes\0"
      "America/Manaus\0America/Marigot\0America/Martinique\0America/Montserrat\0America/Port_of_Spain\0"
      "America/Porto_Velho\0America/Puerto_Rico\0America/Santo_Domingo\0America/St_Barthelemy\0America/St_Kitts\0"
      "America/St_Lucia\0America/St_Thomas\0America/St_Vincent\0America/Tortola\0America/Virgin\0Brazil/West\0"
      "Etc/GMT+4\0" },
    { -240, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Glace_Bay\0America/Goose_Bay\0America/Halifax\0America/Moncton\0America/Thule\0Atlantic/Bermuda\0"
      "Canada/Atlantic\0" },
    { -240, 60, { 9, 1, 6, 1440 }, { 4, 1, 6, 1440 },
      "America/Santiago\0Chile/Continental\0" },
    { -210, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/St_Johns\0Canada/Newfoundland\0" },
    { -180, 0, { 0 }, { 0 },
      "America/Araguaina\0America/Argentina/Buenos_Aires\0America/Argentina/Catamarca\0"
      "America/Argentina/ComodRivadavia\0America/Argentina/Cordoba\0America/Argentina/Jujuy\0"
      "America/Argentina/La_Rioja\0America/Argentina/Mendoza\0America/Argentina/Rio_Gallegos\0"
      "America/Argentina/Salta\0America/Argentina/San_Juan\0America/Argentina/San_Luis\0America/Argentina/Tucuman\0"
      "America/Argentina/Ushuaia\0America/Asuncion\0America/Bahia\0America/Belem\0America/Buenos_Aires\0"
      "America/Catamarca\0America/Cayenne\0America/Cordoba\0America/Coyhaique\0America/Fortaleza\0America/Jujuy\0"
      "America/Maceio\0America/Mendoza\0America/Montevideo\0America/Paramaribo\0America/Punta_Arenas\0"
      "America/Recife\0America/Rosario\0America/Santarem\0America/Sao_Paulo\0Antarctica/Palmer\0Antarctica/Rothera\0"
      "Atlantic/Stanley\0Brazil/East\0Etc/GMT+3\0" },
    { -180, 60, { 3, 2, 0, 120 }, { 11, 1, 0, 120 },
      "America/Miquelon\0" },
    { -120, 0, { 0 }, { 0 },
      "America/Noronha\0Atlantic/South_Georgia\0Brazil/DeNoronha\0Etc/GMT+2\0" },
    { -120, 60, { 3, 5, 0, -60 }, { 10, 5, 0, 0 },
      "America/Godthab\0America/Nuuk\0America/Scoresbysund\0" },
    { -60, 0, { 0 }, { 0 },
      "Atlantic/Cape_Verde\0Etc/GMT+1\0" },
    { -60, 60, { 3, 5, 0, 0 }, { 10, 5, 0, 60 },
      "Atlantic/Azores\0" },
    { 0, 0, { 0 }, { 0 },
      "Africa/Abidjan\0Africa/Accra\0Africa/Bamako\0Africa/Banjul\0Africa/Bissau\0Africa/Casablanca\0Africa/Conakry\0"
      "Africa/Dakar\0Africa/El_Aaiun\0Africa/Freetown\0Africa/Lome\0Africa/Monrovia\0Africa/Nouakchott\0"
      "Africa/Ouagadougou\0Africa/Sao_Tome\0Africa/Timbuktu\0America/Danmarkshavn\0Atlantic/Reykjavik\0"
      "Atlantic/St_Helena\0Etc/GMT\0Etc/GMT+0\0Etc/GMT-0\0Etc/GMT0\0Etc/Greenwich\0Etc/UCT\0Etc/UTC\0Etc/Universal\0"
      "Etc/Zulu\0GMT\0GMT+0\0GMT-0\0GMT0\0Greenwich\0Iceland\0UCT\0UTC\0Universal\0Zulu\0" },
    { 0, 60, { 3, 5, 0, 60 }, { 10, 5, 0, 120 },
      "Atlantic/Canary\0Atlantic/Faeroe\0Atlantic/Faroe\0Atlantic/Madeira\0Eire\0Europe/Belfast\0Europe/Dublin\0"
      "Europe/Guernsey\0Europe/Isle_of_Man\0Europe/Jersey\0Europe/Lisbon\0Europe/London\0GB\0GB-Eire\0Portugal\0WET\0" },
    { 0, 120, { 3, 5, 0, 60 }, { 10, 5, 0, 180 },
      "Antarctica/Troll\0" },
    { 60, 0, { 0 }, { 0 },
      "Africa/Algiers\0Africa/Bangui\0Africa/Brazzaville\0Africa/Douala\0Africa/Kinshasa\0Africa/Lagos\0"
      "Africa/Libreville\0Africa/Luanda\0Africa/Malabo\0Africa/Ndjamena\0Africa/Niamey\0Africa/Porto-Novo\0"
      "Africa/Tunis\0Etc/GMT-1\0" },
    { 60, 60, { 3, 5, 0, 120 }, { 10, 5, 0, 180 },
      "Africa/Ceuta\0Arctic/Longyearbyen\0Atlantic/Jan_Mayen\0CET\0Europe/Amsterdam\0Europe/Andorra\0"
      "Europe/Belgrade\0Europe/Berlin\0Europe/Bratislava\0Europe/Brussels\0Europe/Budapest\0Europe/Busingen\0"
      "Europe/Copenhagen\0Europe/Gibraltar\0Europe/Ljubljana\0Europe/Luxembourg\0Europe/Madrid\0Europe/Malta\0"
      "Europe/Monaco\0Europe/Oslo\0Europe/Paris\0Europe/Podgorica\0Europe/Prague\0Europe/Rome\0Europe/San_Marino\0"
      "Europe/Sarajevo\0Europe/Skopje\0Europe/Stockholm\0Europe/Tirane\0Europe/Vaduz\0Europe/Vatican\0Europe/Vienna\0"
      "Europe/Warsaw\0Europe/Zagreb\0Europe/Zurich\0MET\0Poland\0" },
    { 120, 0, { 0 }, { 0 },
      "Africa/Blantyre\0Africa/Bujumbura\0Africa/Gaborone\0Africa/Harare\0Africa/Johannesburg\0Africa/Juba\0"
      "Africa/Khartoum\0Africa/Kigali\0Africa/Lubumbashi\0Africa/Lusaka\0Africa/Maputo\0Africa/Maseru\0"
      "Africa/Mbabane\0Africa/Tripoli\0Africa/Windhoek\0Etc/GMT-2\0Europe/Kaliningrad\0Libya\0" },
    { 120, 60, { 3, 4, 4, 1560 }, { 10, 5, 0, 120 },
      "Asia/Jerusalem\0Asia/Tel_Aviv\0Israel\0" },
    { 120, 60, { 3, 4, 4, 3000 }, { 10, 4, 4, 3000 },
      "Asia/Gaza\0Asia/Hebron\0" },
    { 120, 60, { 3, 5, 0, 0 }, { 10, 5, 0, 0 },
      "Asia/Beirut\0" },
    { 120, 60, { 3, 5, 0, 180 }, { 10, 5, 0, 240 },
      "Asia/Famagusta\0Asia/Nicosia\0EET\0Europe/Athens\0Europe/Bucharest\0Europe/Chisinau\0Europe/Helsinki\0"
      "Europe/Kiev\0Europe/Kyiv\0Europe/Mariehamn\0Europe/Nicosia\0Europe/Riga\0Europe/Sofia\0Europe/Tallinn\0"
      "Europe/Tiraspol\0Europe/Uzhgorod\0Europe/Vilnius\0Europe/Zaporozhye\0" },
    { 120, 60, { 4, 5, 5, 0 }, { 10, 5, 4, 1440 },
      "Africa/Cairo\0Egypt\0" },
    { 180, 0, { 0 }, { 0 },
      "Africa/Addis_Ababa\0Africa/Asmara\0Africa/Asmera\0Africa/Dar_es_Salaam\0Africa/Djibouti\0Africa/Kampala\0"
      "Africa/Mogadishu\0Africa/Nairobi\0Antarctica/Syowa\0Asia/Aden\0Asia/Amman\0Asia/Baghdad\0Asia/Bahrain\0"
      "Asia/Damascus\0Asia/Istanbul\0Asia/Kuwait\0Asia/Qatar\0Asia/Riyadh\0Etc/GMT-3\0Europe/Istanbul\0Europe/Kirov\0"
      "Europe/Minsk\0Europe/Moscow\0Europe/Simferopol\0Europe/Volgograd\0Indian/Antananarivo\0Indian/Comoro\0"
      "Indian/Mayotte\0Turkey\0W-SU\0" },
    { 210, 0, { 0 }, { 0 },
      "Asia/Tehran\0Iran\0" },
    { 240, 0, { 0 }, { 0 },
      "Asia/Baku\0Asia/Dubai\0Asia/Muscat\0Asia/Tbilisi\0Asia/Yerevan\0Etc/GMT-4\0Europe/Astrakhan\0Europe/Samara\0"
      "Europe/Saratov\0Europe/Ulyanovsk\0Indian/Mahe\0Indian/Mauritius\0Indian/Reunion\0" },
    { 270, 0, { 0 }, { 0 },
      "Asia/Kabul\0" },
    { 300, 0, { 0 }, { 0 },
      "Antarctica/Mawson\0Antarctica/Vostok\0Asia/Almaty\0Asia/Aqtau\0Asia/Aqtobe\0Asia/Ashgabat\0Asia/Ashkhabad\0"
      "Asia/Atyrau\0Asia/Dushanbe\0Asia/Karachi\0Asia/Oral\0Asia/Qostanay\0Asia/Qyzylorda\0Asia/Samarkand\0"
      "Asia/Tashkent\0Asia/Yekaterinburg\0Etc/GMT-5\0Indian/Kerguelen\0Indian/Maldives\0" },
    { 330, 0, { 0 }, { 0 },
      "Asia/Calcutta\0Asia/Colombo\0Asia/Kolkata\0" },
    { 345, 0, { 0 }, { 0 },
      "Asia/Kathmandu\0Asia/Katmandu\0" },
    { 360, 0, { 0 }, { 0 },
      "Asia/Bishkek\0Asia/Dacca\0Asia/Dhaka\0Asia/Kashgar\0Asia/Omsk\0Asia/Thimbu\0Asia/Thimphu\0Asia/Urumqi\0"
      "Etc/GMT-6\0Indian/Chagos\0" },
    { 390, 0, { 0 }, { 0 },
      "Asia/Rangoon\0Asia/Yangon\0Indian/Cocos\0" },
    { 420, 0, { 0 }, { 0 },
      "Antarctica/Davis\0Asia/Bangkok\0Asia/Barnaul\0Asia/Ho_Chi_Minh\0Asia/Hovd\0Asia/Jakarta\0Asia/Krasnoyarsk\0"
      "Asia/Novokuznetsk\0Asia/Novosibirsk\0Asia/Phnom_Penh\0Asia/Pontianak\0Asia/Saigon\0Asia/Tomsk\0"
      "Asia/Vientiane\0Etc/GMT-7\0Indian/Christmas\0" },
    { 480, 0, { 0 }, { 0 },
      "Antarctica/Casey\0Asia/Brunei\0Asia/Choibalsan\0Asia/Chongqing\0Asia/Chungking\0Asia/Harbin\0Asia/Hong_Kong\0"
      "Asia/Irkutsk\0Asia/Kuala_Lumpur\0Asia/Kuching\0Asia/Macao\0Asia/Macau\0Asia/Makassar\0Asia/Manila\0"
      "Asia/Shanghai\0Asia/Singapore\0Asia/Taipei\0Asia/Ujung_Pandang\0Asia/Ulaanbaatar\0Asia/Ulan_Bator\0"
      "Australia/Perth\0Australia/West\0Etc/GMT-8\0Hongkong\0PRC\0ROC\0Singapore\0" },
    { 525, 0, { 0 }, { 0 },
      "Australia/Eucla\0" },
    { 540, 0, { 0 }, { 0 },
      "Asia/Chita\0Asia/Dili\0Asia/Jayapura\0Asia/Khandyga\0Asia/Pyongyang\0Asia/Seoul\0Asia/Tokyo\0Asia/Yakutsk\0"
      "Etc/GMT-9\0Japan\0Pacific/Palau\0ROK\0" },
    { 570, 0, { 0 }, { 0 },
      "Australia/Darwin\0Australia/North\0" },
    { 570, 60, { 10, 1, 0, 120 }, { 4, 1, 0, 180 },
      "Australia/Adelaide\0Australia/Broken_Hill\0Australia/South\0Australia/Yancowinna\0" },
    { 600, 0, { 0 }, { 0 },
      "Antarctica/DumontDUrville\0Asia/Ust-Nera\0Asia/Vladivostok\0Australia/Brisbane\0Australia/Lindeman\0"
      "Australia/Queensland\0Etc/GMT-10\0Pacific/Chuuk\0Pacific/Guam\0Pacific/Port_Moresby\0Pacific/Saipan\0"
      "Pacific/Truk\0Pacific/Yap\0" },
    { 600, 60, { 10, 1, 0, 120 }, { 4, 1, 0, 180 },
      "Antarctica/Macquarie\0Australia/ACT\0Australia/Canberra\0Australia/Currie\0Australia/Hobart\0"
      "Australia/Melbourne\0Australia/NSW\0Australia/Sydney\0Australia/Tasmania\0Australia/Victoria\0" },
    { 630, 30, { 10, 1, 0, 120 }, { 4, 1, 0, 120 },
      "Australia/LHI\0Australia/Lord_Howe\0" },
    { 660, 0, { 0 }, { 0 },
      "Asia/Magadan\0Asia/Sakhalin\0Asia/Srednekolymsk\0Etc/GMT-11\0Pacific/Bougainville\0Pacific/Efate\0"
      "Pacific/Guadalcanal\0Pacific/Kosrae\0Pacific/Noumea\0Pacific/Pohnpei\0Pacific/Ponape\0" },
    { 660, 60, { 10, 1, 0, 120 }, { 4, 1, 0, 180 },
      "Pacific/Norfolk\0" },
    { 720, 0, { 0 }, { 0 },
      "Asia/Anadyr\0Asia/Kamchatka\0Etc/GMT-12\0Kwajalein\0Pacific/Fiji\0Pacific/Funafuti\0Pacific/Kwajalein\0"
      "Pacific/Majuro\0Pacific/Nauru\0Pacific/Tarawa\0Pacific/Wake\0Pacific/Wallis\0" },
    { 720, 60, { 9, 5, 0, 120 }, { 4, 1, 0, 180 },
      "Antarctica/McMurdo\0Antarctica/South_Pole\0NZ\0Pacific/Auckland\0" },
    { 765, 60, { 9, 5, 0, 165 }, { 4, 1, 0, 225 },
      "NZ-CHAT\0Pacific/Chatham\0" },
    { 780, 0, { 0 }, { 0 },
      "Etc/GMT-13\0Pacific/Apia\0Pacific/Enderbury\0Pacific/Fakaofo\0Pacific/Kanton\0Pacific/Tongatapu\0" },
    { 840, 0, { 0 }, { 0 },
      "Etc/GMT-14\0Pacific/Kiritimati\0" },
};
#define RULES (sizeof rules / sizeof *rules)
#define YEARS 68                                        // from 1970 on

static TZTransition changes[RULES * (1 + 2 * YEARS)];
int ti_tz_zone_count;
TZData ti_tz_zone_data[600];
const int ti_tz_alias_count;                            // none, because they all have a line of their own
const TZAlias ti_tz_aliases[1];

// When the clocks change in this year, by what they show right before that.
static int64_t moment_of(const struct change *c, int year) {
    const int is_last = c->week == 5;                   // that's the one before the first in the next month
    struct tm day = { .tm_year = year - 1900, .tm_mon = c->month - 1 + is_last, .tm_mday = 1 };
    timegm(&day);                                       // finds out which day of the week that is
    day.tm_mday += (c->day - day.tm_wday + 7) % 7 + 7 * (is_last ? -1 : c->week - 1);
    day.tm_min = c->minute;
    return timegm(&day);
}

static int by_name(const void *a, const void *b) {
    return strcmp(((const TZData *)a)->canonical_name, ((const TZData *)b)->canonical_name);
}

void zones_start(void) {
    const size_t room = sizeof ti_tz_zone_data / sizeof *ti_tz_zone_data;
    TZTransition *next = changes;
    if (ti_tz_zone_count)
        return;
    for (const struct rules *r = rules; r < rules + RULES; r++) {
        const TZTransition *first = next;
        *next++ = (TZTransition){ INT64_MIN, r->ahead * 60 };
        for (int year = 1970; r->summer && year < 1970 + YEARS; year++, next += 2) {
            const int winter = r->ahead * 60, summer = winter + r->summer * 60;
            const int64_t start = moment_of(&r->start, year) - winter, end = moment_of(&r->end, year) - summer;
            next[start > end] = (TZTransition){ start, summer };   // in the south, summer ends first
            next[start < end] = (TZTransition){ end, winter };
        }
        for (const char *name = r->places; *name && (size_t)ti_tz_zone_count < room; name += strlen(name) + 1)
            ti_tz_zone_data[ti_tz_zone_count++] = (TZData){ name, first, next - first };
    }
    qsort(ti_tz_zone_data, ti_tz_zone_count, sizeof *ti_tz_zone_data, by_name);
}

// QuickJS asks this instead of the C library. RYGAN's time zone is a name like America/Chicago, or something like +05:45.
struct tm *local_time(const time_t *when, struct tm *time) {
    static int place = -1, minutes;
    static const char *zone;
    if (!zone) {
        zone = getenv("TZ") ? getenv("TZ") : "UTC";
        place = ti_tz_find_id(zone);
        if (place < 0 && strlen(zone) == 6)
            minutes = (atoi(zone + 1) * 60 + atoi(zone + 4)) * (*zone == '-' ? -1 : 1);
    }
    time->tm_gmtoff = place < 0 ? minutes * 60 : ti_tz_offset_at_sec(place, *when);
    return time;
}
