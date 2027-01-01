#include "app.h"
#include <ctype.h>
#include <time.h>

#define QSO_MAX_RECORDS 200
#define QSO_MAX_BAND 180
#define QSO_MAX_WORKED_CALLS 1536
#define QSO_MAX_WORKED_GRIDS 768
#define QSO_MAX_WORKED_COUNTRIES 384
#define QSO_MAX_TOKENS 10
#define QSO_PATH_MAX 512
#define QSO_MSG_MAX 64

typedef enum {
    QSO_IDLE = 0,
    QSO_CALLING_CQ,
    QSO_SENT_REPLY,
    QSO_SENT_REPORT,
    QSO_SENT_RREPORT,
    QSO_SENT_RR73,
    QSO_COMPLETE
} QsoStage;

typedef struct {
    char call[16];
    char grid[8];
    char dxcc[40];
    int cq_zone;
    int itu_zone;
    float snr;
    float df;
    double utc;
    int is_cq;
    ModeId mode;
} BandSpot;

typedef struct {
    char call[16];
    char grid[8];
    char dxcc[40];
    int cq_zone;
    int itu_zone;
    char rst_sent[8];
    char rst_rcvd[8];
    char band[8];
    double freq_mhz;
    char mode[8];
    char date[10];
    char time_on[8];
    char time_off[8];
    char contest[16];
    char exchange[32];
} QsoRecord;

typedef struct {
    CRITICAL_SECTION lock;
    int inited;
    QsoStage stage;
    int active;
    ModeId mode;
    char their_call[16];
    char their_grid[8];
    char their_dxcc[40];
    int their_cq;
    int their_itu;
    int their_worked;
    int new_country;
    int new_grid;
    int their_report_valid;
    int their_report;
    int my_report;
    char their_exchange[32];
    char pending_msg[QSO_MSG_MAX];
    float pending_freq;
    int pending_valid;
    char last_sent_msg[QSO_MSG_MAX];
    float last_tx_freq;
    int last_tx_slot;
    double last_tx_utc;
    double last_rx_utc;
    int tx_count;
    int retry_count;
    int retry_limit;
    int auto_enabled;
    int review_before_tx;
    int stop_on_73;
    int retry_exhausted;
    char contest[8];
    char exchange[32];
    double started_utc;
    double completed_utc;
    char last_error[160];
    char auto_block_reason[160];
    float tx_freq;
    int log_version;
    int band_version;
} QsoEngine;

typedef struct {
    const char *prefix;
    const char *entity;
    int cq;
    int itu;
} DxccEntry;

typedef struct {
    int is_cq;
    int valid;
    int has_two_calls;
    char call1[16];
    char call2[16];
    char grid[8];
    int has_grid;
    int has_report;
    int report;
    int report_r;
    int has_rr73;
    int has_73;
    int has_rrr;
    int has_tu;
    int has_r_token;
    int has_exchange;
    char exchange[48];
    char payload[80];
    int token_count;
    char tokens[QSO_MAX_TOKENS][24];
} ParsedMsg;

static QsoEngine g_q;
static int qso_last_completed = 0;
static QsoRecord qso_last_record;
static QsoRecord g_records[QSO_MAX_RECORDS];
static int g_record_count = 0;
static int g_log_total = 0;
static char g_worked_calls[QSO_MAX_WORKED_CALLS][16];
static int g_worked_call_n = 0;
static char g_worked_grids[QSO_MAX_WORKED_GRIDS][8];
static int g_worked_grid_n = 0;
static char g_worked_countries[QSO_MAX_WORKED_COUNTRIES][40];
static int g_worked_country_n = 0;
static BandSpot g_band[QSO_MAX_BAND];
static int g_band_count = 0;
static int g_band_head = 0;
static char g_adif_path[QSO_PATH_MAX] = "";

static const DxccEntry kDxcc[] = {
    /* United States and territories */
    {"W", "United States", 5, 8}, {"K", "United States", 5, 8}, {"N", "United States", 5, 8},
    {"AA", "United States", 5, 8}, {"AB", "United States", 5, 8}, {"AC", "United States", 5, 8},
    {"AD", "United States", 5, 8}, {"AE", "United States", 5, 8}, {"AF", "United States", 5, 8},
    {"AG", "United States", 5, 8}, {"AH", "United States", 5, 8}, {"AI", "United States", 5, 8},
    {"AJ", "United States", 5, 8}, {"AK", "United States", 5, 8}, {"AL", "United States", 5, 8},
    {"KH6", "Hawaii", 31, 61}, {"KH7", "Hawaii", 31, 61}, {"KL7", "Alaska", 1, 1},
    {"KH0", "Mariana Islands", 27, 64}, {"KH2", "Guam", 27, 64}, {"KH8", "American Samoa", 32, 62},
    {"KH9", "Wake Island", 31, 65}, {"KP1", "Navassa Island", 8, 11}, {"KP2", "US Virgin Islands", 8, 11},
    {"KP4", "Puerto Rico", 8, 11},
    /* Canada and Mexico */
    {"VE", "Canada", 5, 4}, {"VA", "Canada", 5, 4}, {"VB", "Canada", 5, 4}, {"VC", "Canada", 5, 4},
    {"VD", "Canada", 5, 4}, {"VF", "Canada", 5, 4}, {"VG", "Canada", 5, 4}, {"VO", "Canada", 5, 4},
    {"VY", "Canada", 5, 4}, {"XE", "Mexico", 6, 10}, {"XF", "Revillagigedo", 6, 10},
    /* Central America and Caribbean */
    {"CO", "Cuba", 8, 11}, {"CM", "Cuba", 8, 11}, {"CL", "Cuba", 8, 11},
    {"HI", "Dominican Republic", 8, 11}, {"HH", "Haiti", 8, 11}, {"6Y", "Jamaica", 8, 11},
    {"C6", "Bahamas", 8, 11}, {"8P", "Barbados", 8, 11}, {"9Y", "Trinidad & Tobago", 9, 11},
    {"8R", "Guyana", 9, 12}, {"PZ", "Suriname", 9, 12}, {"FY", "French Guiana", 9, 12},
    {"FG", "Guadeloupe", 8, 11}, {"FM", "Martinique", 8, 11}, {"J6", "St Lucia", 8, 11},
    {"J7", "Dominica", 8, 11}, {"J8", "St Vincent", 8, 11}, {"J3", "Grenada", 8, 11},
    {"V2", "Antigua & Barbuda", 8, 11}, {"V4", "St Kitts & Nevis", 8, 11},
    {"VP2M", "Montserrat", 8, 11}, {"VP2E", "Anguilla", 8, 11}, {"VP2V", "British Virgin Is", 8, 11},
    {"VP5", "Turks & Caicos", 8, 11}, {"ZF", "Cayman Islands", 8, 11}, {"VP9", "Bermuda", 5, 11},
    {"P4", "Aruba", 9, 11}, {"PJ2", "Curacao", 9, 11}, {"PJ4", "Bonaire", 9, 11},
    {"PJ5", "St Eustatius", 8, 11}, {"PJ6", "Saba", 8, 11}, {"PJ7", "Sint Maarten", 8, 11},
    {"VP8", "Falkland Islands", 13, 16},
    /* South America */
    {"PY", "Brazil", 11, 15}, {"PP", "Brazil", 11, 15}, {"PQ", "Brazil", 11, 15}, {"PR", "Brazil", 11, 15},
    {"PS", "Brazil", 11, 15}, {"PT", "Brazil", 11, 15}, {"PU", "Brazil", 11, 15}, {"PV", "Brazil", 11, 15},
    {"PW", "Brazil", 11, 15}, {"PX", "Brazil", 11, 15}, {"ZV", "Brazil", 11, 15}, {"ZW", "Brazil", 11, 15},
    {"ZX", "Brazil", 11, 15}, {"ZY", "Brazil", 11, 15}, {"ZZ", "Brazil", 11, 15},
    {"LU", "Argentina", 13, 14}, {"AY", "Argentina", 13, 14}, {"CE", "Chile", 12, 14},
    {"XQ", "Chile", 12, 14}, {"XR", "Chile", 12, 14}, {"OA", "Peru", 10, 12}, {"OC", "Peru", 10, 12},
    {"HK", "Colombia", 9, 12}, {"HJ", "Colombia", 9, 12},
    {"5J", "Colombia", 9, 12}, {"5K", "Colombia", 9, 12}, {"YV", "Venezuela", 9, 12},
    {"YW", "Venezuela", 9, 12}, {"YX", "Venezuela", 9, 12}, {"YY", "Venezuela", 9, 12},
    {"HC", "Ecuador", 10, 12}, {"HD", "Ecuador", 10, 12}, {"CP", "Bolivia", 10, 14},
    {"ZP", "Paraguay", 11, 14}, {"CX", "Uruguay", 13, 14}, {"CV", "Uruguay", 13, 14},
    /* British Isles */
    {"G", "England", 14, 27}, {"M", "England", 14, 27}, {"2E", "England", 14, 27},
    {"GM", "Scotland", 14, 27}, {"MM", "Scotland", 14, 27}, {"2M", "Scotland", 14, 27},
    {"GW", "Wales", 14, 27}, {"MW", "Wales", 14, 27}, {"2W", "Wales", 14, 27},
    {"GI", "Northern Ireland", 14, 27}, {"MI", "Northern Ireland", 14, 27}, {"2I", "Northern Ireland", 14, 27},
    {"GD", "Isle of Man", 14, 27}, {"MD", "Isle of Man", 14, 27}, {"2D", "Isle of Man", 14, 27},
    {"GJ", "Jersey", 14, 27}, {"MJ", "Jersey", 14, 27}, {"2J", "Jersey", 14, 27},
    {"GU", "Guernsey", 14, 27}, {"MU", "Guernsey", 14, 27}, {"2U", "Guernsey", 14, 27},
    {"EI", "Ireland", 14, 27}, {"EJ", "Ireland", 14, 27},
    /* Western and central Europe */
    {"F", "France", 14, 27}, {"TM", "France", 14, 27}, {"TK", "Corsica", 15, 28},
    {"ON", "Belgium", 14, 27}, {"OO", "Belgium", 14, 27}, {"OP", "Belgium", 14, 27},
    {"OQ", "Belgium", 14, 27}, {"OR", "Belgium", 14, 27}, {"OS", "Belgium", 14, 27}, {"OT", "Belgium", 14, 27},
    {"PA", "Netherlands", 14, 27}, {"PB", "Netherlands", 14, 27}, {"PC", "Netherlands", 14, 27},
    {"PD", "Netherlands", 14, 27}, {"PE", "Netherlands", 14, 27}, {"PF", "Netherlands", 14, 27},
    {"PG", "Netherlands", 14, 27}, {"PH", "Netherlands", 14, 27}, {"PI", "Netherlands", 14, 27},
    {"DA", "Fed Rep Germany", 14, 28}, {"DB", "Fed Rep Germany", 14, 28}, {"DC", "Fed Rep Germany", 14, 28},
    {"DD", "Fed Rep Germany", 14, 28}, {"DF", "Fed Rep Germany", 14, 28}, {"DG", "Fed Rep Germany", 14, 28},
    {"DH", "Fed Rep Germany", 14, 28}, {"DJ", "Fed Rep Germany", 14, 28}, {"DK", "Fed Rep Germany", 14, 28},
    {"DL", "Fed Rep Germany", 14, 28}, {"DM", "Fed Rep Germany", 14, 28}, {"DO", "Fed Rep Germany", 14, 28},
    {"DP", "Fed Rep Germany", 14, 28}, {"DQ", "Fed Rep Germany", 14, 28}, {"DR", "Fed Rep Germany", 14, 28},
    {"HB", "Switzerland", 14, 28}, {"HB9", "Switzerland", 14, 28}, {"HB0", "Liechtenstein", 14, 28},
    {"OE", "Austria", 15, 28}, {"I", "Italy", 15, 28}, {"IK", "Italy", 15, 28}, {"IZ", "Italy", 15, 28},
    {"IU", "Italy", 15, 28}, {"IS", "Sardinia", 15, 28}, {"IT9", "Sicily", 15, 28},
    {"CT", "Portugal", 14, 37}, {"CS", "Portugal", 14, 37}, {"EA", "Spain", 14, 37},
    {"EB", "Spain", 14, 37}, {"EC", "Spain", 14, 37}, {"ED", "Spain", 14, 37}, {"EE", "Spain", 14, 37},
    {"EF", "Spain", 14, 37}, {"EG", "Spain", 14, 37}, {"EH", "Spain", 14, 37},
    {"EA8", "Canary Islands", 33, 36}, {"EA6", "Balearic Islands", 14, 37},
    {"ZB", "Gibraltar", 14, 37}, {"ZG", "Gibraltar", 14, 37}, {"9H", "Malta", 15, 28},
    /* Nordics and Baltics */
    {"SM", "Sweden", 14, 18}, {"SA", "Sweden", 14, 18}, {"SB", "Sweden", 14, 18}, {"SC", "Sweden", 14, 18},
    {"SD", "Sweden", 14, 18}, {"SE", "Sweden", 14, 18}, {"SF", "Sweden", 14, 18}, {"SG", "Sweden", 14, 18},
    {"SH", "Sweden", 14, 18}, {"SI", "Sweden", 14, 18}, {"SJ", "Sweden", 14, 18}, {"SK", "Sweden", 14, 18},
    {"SL", "Sweden", 14, 18},
    {"LA", "Norway", 14, 18}, {"LB", "Norway", 14, 18}, {"LC", "Norway", 14, 18}, {"LD", "Norway", 14, 18},
    {"LE", "Norway", 14, 18}, {"LF", "Norway", 14, 18}, {"LG", "Norway", 14, 18}, {"LH", "Norway", 14, 18},
    {"LI", "Norway", 14, 18}, {"LJ", "Norway", 14, 18}, {"LK", "Norway", 14, 18}, {"LL", "Norway", 14, 18},
    {"LM", "Norway", 14, 18}, {"LN", "Norway", 14, 18},
    {"OH", "Finland", 15, 18}, {"OF", "Finland", 15, 18}, {"OG", "Finland", 15, 18}, {"OI", "Finland", 15, 18},
    {"OZ", "Denmark", 14, 18}, {"OU", "Denmark", 14, 18}, {"OV", "Denmark", 14, 18}, {"OW", "Denmark", 14, 18},
    {"OX", "Greenland", 40, 5}, {"OY", "Faroe Islands", 14, 18}, {"TF", "Iceland", 40, 17},
    {"JW", "Svalbard", 40, 18}, {"JX", "Jan Mayen", 40, 18},
    {"YL", "Latvia", 15, 29}, {"LY", "Lithuania", 15, 29}, {"ES", "Estonia", 15, 29},
    /* Central and eastern Europe */
    {"SP", "Poland", 15, 28}, {"SQ", "Poland", 15, 28}, {"SR", "Poland", 15, 28}, {"SN", "Poland", 15, 28},
    {"SO", "Poland", 15, 28}, {"HF", "Poland", 15, 28}, {"3Z", "Poland", 15, 28},
    {"OK", "Czech Republic", 15, 28}, {"OL", "Czech Republic", 15, 28}, {"OM", "Slovakia", 15, 28},
    {"HA", "Hungary", 15, 28}, {"HG", "Hungary", 15, 28}, {"YO", "Romania", 20, 28}, {"YR", "Romania", 20, 28},
    {"LZ", "Bulgaria", 20, 28}, {"9A", "Croatia", 15, 28}, {"S5", "Slovenia", 15, 28},
    {"E7", "Bosnia-Herzegovina", 15, 28}, {"YU", "Serbia", 15, 28}, {"YT", "Serbia", 15, 28},
    {"4O", "Montenegro", 15, 28}, {"Z3", "North Macedonia", 15, 28}, {"ZA", "Albania", 15, 28},
    {"Z6", "Kosovo", 15, 28}, {"UR", "Ukraine", 16, 29}, {"US", "Ukraine", 16, 29}, {"UT", "Ukraine", 16, 29},
    {"UU", "Ukraine", 16, 29}, {"UV", "Ukraine", 16, 29}, {"UW", "Ukraine", 16, 29}, {"UX", "Ukraine", 16, 29},
    {"UY", "Ukraine", 16, 29}, {"UZ", "Ukraine", 16, 29}, {"EM", "Ukraine", 16, 29}, {"EO", "Ukraine", 16, 29},
    {"EU", "Belarus", 16, 29}, {"EW", "Belarus", 16, 29}, {"ER", "Moldova", 16, 29},
    /* Russia and Caucasus / Central Asia */
    {"RA", "European Russia", 16, 29}, {"RU", "European Russia", 16, 29}, {"RV", "European Russia", 16, 29},
    {"RW", "European Russia", 16, 29}, {"RX", "European Russia", 16, 29}, {"RZ", "European Russia", 16, 29},
    {"RN", "European Russia", 16, 29}, {"RK", "European Russia", 16, 29}, {"RM", "European Russia", 16, 29},
    {"RO", "European Russia", 16, 29}, {"RP", "European Russia", 16, 29}, {"RQ", "European Russia", 16, 29},
    {"RT", "European Russia", 16, 29}, {"UA", "European Russia", 16, 29}, {"UB", "European Russia", 16, 29},
    {"UC", "European Russia", 16, 29}, {"UD", "European Russia", 16, 29}, {"UE", "European Russia", 16, 29},
    {"UF", "European Russia", 16, 29}, {"UG", "European Russia", 16, 29}, {"UH", "European Russia", 16, 29},
    {"UI", "European Russia", 16, 29}, {"UA9", "Asiatic Russia", 17, 30}, {"RA9", "Asiatic Russia", 17, 30},
    {"R9", "Asiatic Russia", 17, 30}, {"RV9", "Asiatic Russia", 17, 30}, {"RW9", "Asiatic Russia", 17, 30},
    {"RX9", "Asiatic Russia", 17, 30}, {"RZ9", "Asiatic Russia", 17, 30}, {"UA0", "Asiatic Russia", 18, 32},
    {"RA0", "Asiatic Russia", 18, 32}, {"R0", "Asiatic Russia", 18, 32},
    {"UN", "Kazakhstan", 17, 30}, {"EX", "Kyrgyzstan", 17, 30}, {"EY", "Tajikistan", 17, 30},
    {"EZ", "Turkmenistan", 17, 30}, {"UK", "Uzbekistan", 17, 30},
    {"TA", "Turkey", 20, 39}, {"TB", "Turkey", 20, 39}, {"TC", "Turkey", 20, 39},
    {"4J", "Azerbaijan", 21, 39}, {"EK", "Armenia", 21, 39}, {"4L", "Georgia", 21, 39},
    /* Middle East */
    {"4X", "Israel", 20, 39}, {"4Z", "Israel", 20, 39}, {"JY", "Jordan", 20, 39},
    {"YK", "Syria", 20, 39}, {"OD", "Lebanon", 20, 39}, {"HZ", "Saudi Arabia", 21, 39},
    {"7Z", "Saudi Arabia", 21, 39}, {"A9", "Bahrain", 21, 39}, {"A7", "Qatar", 21, 39},
    {"A6", "United Arab Emirates", 21, 39}, {"A4", "Oman", 21, 39}, {"9K", "Kuwait", 21, 39},
    {"YI", "Iraq", 21, 39}, {"EP", "Iran", 21, 40}, {"5B", "Cyprus", 20, 39}, {"H2", "Cyprus", 20, 39},
    /* South and central Asia */
    {"VU", "India", 22, 41}, {"VT", "India", 22, 41}, {"VW", "India", 22, 41},
    {"VU4", "Andaman & Nicobar", 26, 49}, {"VU7", "Lakshadweep", 22, 41},
    {"AP", "Pakistan", 22, 41}, {"S2", "Bangladesh", 22, 41}, {"4S", "Sri Lanka", 22, 41},
    {"9N", "Nepal", 22, 41}, {"A5", "Bhutan", 22, 41}, {"8Q", "Maldives", 22, 41},
    /* East and southeast Asia */
    {"HS", "Thailand", 26, 49}, {"E2", "Thailand", 26, 49}, {"XU", "Cambodia", 26, 49},
    {"XW", "Laos", 26, 49}, {"XV", "Vietnam", 26, 49}, {"3W", "Vietnam", 26, 49},
    {"XZ", "Myanmar", 26, 49}, {"9M", "Malaysia", 28, 54}, {"9W", "Malaysia", 28, 54},
    {"9V", "Singapore", 28, 54}, {"V8", "Brunei", 28, 54}, {"YB", "Indonesia", 28, 54},
    {"YC", "Indonesia", 28, 54}, {"YD", "Indonesia", 28, 54}, {"YE", "Indonesia", 28, 54},
    {"YF", "Indonesia", 28, 54}, {"YG", "Indonesia", 28, 54}, {"YH", "Indonesia", 28, 54},
    {"DU", "Philippines", 27, 50}, {"DV", "Philippines", 27, 50}, {"DW", "Philippines", 27, 50},
    {"DX", "Philippines", 27, 50}, {"DY", "Philippines", 27, 50}, {"DZ", "Philippines", 27, 50},
    {"BV", "Taiwan", 24, 44}, {"BU", "Taiwan", 24, 44}, {"BX", "Taiwan", 24, 44},
    {"BY", "China", 24, 44}, {"BA", "China", 24, 44}, {"BD", "China", 24, 44}, {"BG", "China", 24, 44},
    {"BH", "China", 24, 44}, {"BI", "China", 24, 44}, {"BJ", "China", 24, 44}, {"BL", "China", 24, 44},
    {"BM", "China", 24, 44}, {"BO", "China", 24, 44}, {"BP", "China", 24, 44}, {"BQ", "China", 24, 44},
    {"BR", "China", 24, 44}, {"BS", "China", 24, 44}, {"BT", "China", 24, 44}, {"BW", "China", 24, 44},
    {"VR", "Hong Kong", 24, 44}, {"XX9", "Macao", 24, 44},
    {"JA", "Japan", 25, 45}, {"JE", "Japan", 25, 45}, {"JF", "Japan", 25, 45}, {"JG", "Japan", 25, 45},
    {"JH", "Japan", 25, 45}, {"JI", "Japan", 25, 45}, {"JJ", "Japan", 25, 45}, {"JK", "Japan", 25, 45},
    {"JL", "Japan", 25, 45}, {"JM", "Japan", 25, 45}, {"JN", "Japan", 25, 45}, {"JO", "Japan", 25, 45},
    {"JP", "Japan", 25, 45}, {"JQ", "Japan", 25, 45}, {"JR", "Japan", 25, 45}, {"JS", "Japan", 25, 45},
    {"7J", "Japan", 25, 45}, {"7K", "Japan", 25, 45}, {"7L", "Japan", 25, 45}, {"7M", "Japan", 25, 45},
    {"7N", "Japan", 25, 45}, {"8J", "Japan", 25, 45}, {"JD1", "Ogasawara", 27, 45},
    {"HL", "South Korea", 25, 44}, {"DS", "South Korea", 25, 44}, {"DT", "South Korea", 25, 44},
    {"D7", "South Korea", 25, 44}, {"6K", "South Korea", 25, 44}, {"6L", "South Korea", 25, 44},
    {"6M", "South Korea", 25, 44}, {"P5", "North Korea", 25, 44}, {"JT", "Mongolia", 23, 32},
    {"JU", "Mongolia", 23, 32},
    /* Oceania */
    {"VK", "Australia", 30, 59}, {"VK9X", "Christmas Island", 29, 54}, {"VK9C", "Cocos Islands", 29, 54},
    {"VK9N", "Norfolk Island", 32, 60}, {"VK9L", "Lord Howe Island", 30, 60},
    {"VK9W", "Willis Island", 30, 55}, {"VK9M", "Mellish Reef", 30, 55},
    {"ZL", "New Zealand", 32, 60}, {"ZL7", "Chatham Islands", 32, 60}, {"ZL8", "Kermadec Islands", 32, 60},
    {"ZL9", "Auckland Islands", 32, 60}, {"3D2", "Fiji", 32, 56}, {"FK", "New Caledonia", 32, 56},
    {"YJ", "Vanuatu", 32, 56}, {"FW", "Wallis & Futuna", 32, 62}, {"A3", "Tonga", 32, 62},
    {"5W", "Samoa", 32, 62}, {"E5", "Cook Islands", 32, 62}, {"E6", "Niue", 32, 62},
    {"ZK3", "Tokelau", 31, 62}, {"T2", "Tuvalu", 31, 65}, {"T3", "Kiribati", 31, 65},
    {"C2", "Nauru", 31, 65}, {"T8", "Palau", 27, 64}, {"V6", "Micronesia", 27, 65},
    {"V7", "Marshall Islands", 31, 65}, {"H4", "Solomon Islands", 28, 51}, {"P2", "Papua New Guinea", 28, 51},
    {"4W", "Timor-Leste", 28, 54},
    /* Africa */
    {"7X", "Algeria", 33, 37}, {"CN", "Morocco", 33, 37}, {"3V", "Tunisia", 33, 37},
    {"5A", "Libya", 34, 38}, {"SU", "Egypt", 34, 38}, {"ST", "Sudan", 34, 48},
    {"Z8", "South Sudan", 34, 48}, {"ET", "Ethiopia", 37, 48}, {"E3", "Eritrea", 37, 48},
    {"J2", "Djibouti", 37, 48}, {"T5", "Somalia", 37, 48}, {"5Z", "Kenya", 37, 48},
    {"5X", "Uganda", 37, 48}, {"5H", "Tanzania", 37, 53}, {"9X", "Rwanda", 36, 52},
    {"9U", "Burundi", 36, 52}, {"9Q", "DR Congo", 36, 52}, {"9R", "DR Congo", 36, 52},
    {"9S", "DR Congo", 36, 52}, {"9T", "DR Congo", 36, 52}, {"TN", "Congo", 36, 52},
    {"TR", "Gabon", 36, 47}, {"TJ", "Cameroon", 36, 47}, {"TL", "Central African Rep", 36, 47},
    {"TT", "Chad", 36, 47}, {"5N", "Nigeria", 35, 46}, {"5U", "Niger", 35, 46},
    {"TY", "Benin", 35, 46}, {"5V", "Togo", 35, 46}, {"9G", "Ghana", 35, 46},
    {"XT", "Burkina Faso", 35, 46}, {"TU", "Cote d'Ivoire", 35, 46}, {"EL", "Liberia", 35, 46},
    {"9L", "Sierra Leone", 35, 46}, {"3X", "Guinea", 35, 46}, {"J5", "Guinea-Bissau", 35, 46},
    {"C5", "Gambia", 35, 46}, {"6V", "Senegal", 35, 46}, {"6W", "Senegal", 35, 46},
    {"5T", "Mauritania", 35, 46}, {"TZ", "Mali", 35, 46}, {"D4", "Cape Verde", 35, 46},
    {"S9", "Sao Tome & Principe", 36, 47}, {"D2", "Angola", 36, 52}, {"D3", "Angola", 36, 52},
    {"9I", "Zambia", 36, 53}, {"Z2", "Zimbabwe", 38, 53}, {"7Q", "Malawi", 37, 53},
    {"C9", "Mozambique", 37, 53}, {"A2", "Botswana", 38, 57}, {"V5", "Namibia", 38, 57},
    {"ZS", "South Africa", 38, 57}, {"ZR", "South Africa", 38, 57}, {"ZT", "South Africa", 38, 57},
    {"ZU", "South Africa", 38, 57}, {"7P", "Lesotho", 38, 57}, {"3DA0", "Eswatini", 38, 57},
    {"5R", "Madagascar", 39, 53}, {"3B8", "Mauritius", 39, 53}, {"3B9", "Rodrigues", 39, 53},
    {"FR", "Reunion", 39, 53}, {"D6", "Comoros", 39, 53}, {"FH", "Mayotte", 39, 53},
    {"S7", "Seychelles", 39, 53},
    /* Antarctica and remote islands */
    {"CE9", "Antarctica", 0, 0}, {"DP0", "Antarctica", 0, 0}, {"FT5Y", "Amsterdam & St Paul", 0, 0},
    {"FT5Z", "Crozet", 0, 0}, {"FT5W", "Crozet", 0, 0}, {"FT5X", "Kerguelen", 0, 0},
    {"FT5E", "Kerguelen", 0, 0}, {"VP8G", "South Georgia", 13, 16}, {"VP8O", "South Orkney", 13, 16},
    {"VP8S", "South Sandwich", 13, 16}, {"VP8T", "South Shetland", 13, 16}
};

static int table_count(void) { return (int)(sizeof(kDxcc) / sizeof(kDxcc[0])); }

static void str_upper(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    for (; src[i] && i + 1 < dst_sz; i++) dst[i] = (char)toupper((unsigned char)src[i]);
    dst[i] = '\0';
}

static void trim_copy(char *dst, int dst_sz, const char *src) {
    if (!dst || dst_sz <= 0) return;
    if (!src) { dst[0] = '\0'; return; }
    while (*src && isspace((unsigned char)*src)) src++;
    int len = (int)strlen(src);
    while (len > 0 && isspace((unsigned char)src[len - 1])) len--;
    if (len >= dst_sz) len = dst_sz - 1;
    memcpy(dst, src, (size_t)len);
    dst[len] = '\0';
}

static int str_ieq(const char *a, const char *b) {
    if (!a || !b) return 0;
    return _stricmp(a, b) == 0;
}

static void format_report(int value, char *out, int out_sz) {
    if (value >= 0) snprintf(out, out_sz, "+%02d", value);
    else snprintf(out, out_sz, "-%02d", -value);
}

static int is_grid_token(const char *t) {
    int len = (int)strlen(t);
    if (len != 4 && len != 6) return 0;
    if (t[0] < 'A' || t[0] > 'R' || t[1] < 'A' || t[1] > 'R') return 0;
    if (!isdigit((unsigned char)t[2]) || !isdigit((unsigned char)t[3])) return 0;
    if (len == 6) {
        if (t[4] < 'A' || t[4] > 'X' || t[5] < 'A' || t[5] > 'X') return 0;
    }
    return 1;
}

static int is_keyword_token(const char *t) {
    static const char *kw[] = {
        "CQ", "DE", "QRZ", "TEST", "FD", "RU", "POTA", "SOTA", "DX", "NA", "EU", "AS", "AF",
        "SA", "OC", "JA", "RR73", "RRR", "73", "TU", "R", "QRP", "AM", "MM", "P", "M", "ABT",
        "TNX", "GL", "TU73", "AR", "SK", "KN", NULL
    };
    for (int i = 0; kw[i]; i++) if (str_ieq(t, kw[i])) return 1;
    return 0;
}

static int is_callsign_token(const char *t) {
    int len = (int)strlen(t);
    if (len < 3 || len > 13) return 0;
    if (is_keyword_token(t)) return 0;
    if (is_grid_token(t)) return 0;
    int letters = 0, digits = 0, slashes = 0;
    for (int i = 0; i < len; i++) {
        char c = t[i];
        if (isalpha((unsigned char)c)) letters++;
        else if (isdigit((unsigned char)c)) digits++;
        else if (c == '/') slashes++;
        else if (c == '<' || c == '>') continue;
        else return 0;
    }
    if (slashes > 1) return 0;
    if (letters < 2 || digits < 1) return 0;
    return 1;
}

static int parse_report_token(const char *t, int *val, int *is_r) {
    if (!t || !t[0]) return 0;
    int i = 0;
    if (t[0] == 'R' && t[1] != '\0') { *is_r = 1; i = 1; } else { *is_r = 0; }
    int sign = 1;
    if (t[i] == '+') { sign = 1; i++; }
    else if (t[i] == '-') { sign = -1; i++; }
    if (!isdigit((unsigned char)t[i])) return 0;
    int digits = 0, v = 0;
    while (isdigit((unsigned char)t[i])) {
        v = v * 10 + (t[i] - '0');
        i++; digits++;
        if (digits > 2) return 0;
    }
    if (t[i] != '\0') return 0;
    if (v > 30) return 0;
    *val = sign * v;
    return 1;
}

static int split_tokens(const char *text, char tokens[][24], int max_tokens) {
    char buf[256];
    str_upper(buf, sizeof(buf), text ? text : "");
    int n = 0;
    char *p = buf;
    while (*p && n < max_tokens) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;
        char *start = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if (*p) *p++ = '\0';
        int len = (int)strlen(start);
        while (len > 0 && (start[len - 1] == ';' || start[len - 1] == ',')) start[--len] = '\0';
        if (len > 0) {
            snprintf(tokens[n], 24, "%.23s", start);
            n++;
        }
    }
    return n;
}

static void parse_message(const char *text, ParsedMsg *p) {
    memset(p, 0, sizeof(*p));
    p->token_count = split_tokens(text, p->tokens, QSO_MAX_TOKENS);
    if (p->token_count <= 0) return;
    int start = 0;
    if (str_ieq(p->tokens[0], "CQ")) {
        p->is_cq = 1;
        int found = 0;
        for (int i = 1; i < p->token_count; i++) {
            if (!found && is_callsign_token(p->tokens[i])) {
                snprintf(p->call1, sizeof(p->call1), "%s", p->tokens[i]);
                found = 1;
                start = i + 1;
            } else if (found && is_grid_token(p->tokens[i]) && !p->has_grid) {
                snprintf(p->grid, sizeof(p->grid), "%s", p->tokens[i]);
                p->has_grid = 1;
            }
        }
        p->valid = found;
        snprintf(p->payload, sizeof(p->payload), "%s", p->has_grid ? p->grid : "");
        return;
    }
    if (str_ieq(p->tokens[0], "TU") && p->token_count >= 3 &&
        is_callsign_token(p->tokens[1]) && is_callsign_token(p->tokens[2])) {
        p->has_tu = 1;
        start = 1;
    }
    if (p->token_count - start >= 2 && is_callsign_token(p->tokens[start]) &&
        is_callsign_token(p->tokens[start + 1])) {
        p->has_two_calls = 1;
        p->valid = 1;
        snprintf(p->call1, sizeof(p->call1), "%s", p->tokens[start]);
        snprintf(p->call2, sizeof(p->call2), "%s", p->tokens[start + 1]);
        int pidx = 0;
        for (int i = start + 2; i < p->token_count; i++) {
            const char *tok = p->tokens[i];
            if (pidx < (int)sizeof(p->payload) - 1) {
                int used = (int)strlen(p->payload);
                snprintf(p->payload + used, sizeof(p->payload) - (size_t)used, "%s%s",
                         used ? " " : "", tok);
            }
            if (str_ieq(tok, "RR73")) { p->has_rr73 = 1; continue; }
            if (str_ieq(tok, "RRR")) { p->has_rrr = 1; continue; }
            if (str_ieq(tok, "73")) { p->has_73 = 1; continue; }
            if (str_ieq(tok, "TU")) { p->has_tu = 1; continue; }
            if (str_ieq(tok, "R")) { p->has_r_token = 1; continue; }
            int rv = 0, isr = 0;
            if (parse_report_token(tok, &rv, &isr)) {
                if (!p->has_report) {
                    p->has_report = 1;
                    p->report = rv;
                    p->report_r = isr;
                }
                continue;
            }
            if (is_grid_token(tok) && !p->has_grid) {
                snprintf(p->grid, sizeof(p->grid), "%s", tok);
                p->has_grid = 1;
                continue;
            }
            p->has_exchange = 1;
            if (p->exchange[0]) strncat(p->exchange, " ", sizeof(p->exchange) - strlen(p->exchange) - 1);
            strncat(p->exchange, tok, sizeof(p->exchange) - strlen(p->exchange) - 1);
            pidx++;
        }
    }
}

static void extract_station(const char *text, char *call, int call_sz, char *grid, int grid_sz, int *is_cq) {
    if (call && call_sz > 0) call[0] = '\0';
    if (grid && grid_sz > 0) grid[0] = '\0';
    if (is_cq) *is_cq = 0;
    ParsedMsg p;
    parse_message(text, &p);
    if (!p.valid) {
        for (int i = 0; i < p.token_count; i++) {
            if (is_callsign_token(p.tokens[i]) && !str_ieq(p.tokens[i], g_app.callsign)) {
                if (call) snprintf(call, (size_t)call_sz, "%s", p.tokens[i]);
                break;
            }
        }
        for (int i = 0; i < p.token_count; i++) {
            if (is_grid_token(p.tokens[i])) { if (grid) snprintf(grid, (size_t)grid_sz, "%s", p.tokens[i]); break; }
        }
        return;
    }
    if (p.is_cq) {
        if (is_cq) *is_cq = 1;
        if (call) snprintf(call, (size_t)call_sz, "%s", p.call1);
        if (grid && p.has_grid) snprintf(grid, (size_t)grid_sz, "%s", p.grid);
        return;
    }
    if (p.has_two_calls) {
        int c1_is_me = str_ieq(p.call1, g_app.callsign);
        if (call) snprintf(call, (size_t)call_sz, "%s", c1_is_me ? p.call2 : p.call1);
        if (grid && p.has_grid) snprintf(grid, (size_t)grid_sz, "%s", p.grid);
    }
}

static void call_base(const char *call, char *base, int base_sz) {
    char tmp[24];
    str_upper(tmp, sizeof(tmp), call ? call : "");
    char *slash = strchr(tmp, '/');
    if (slash) {
        char *suffix = slash + 1;
        if (str_ieq(suffix, "P") || str_ieq(suffix, "M") || str_ieq(suffix, "MM") ||
            str_ieq(suffix, "AM") || str_ieq(suffix, "QRP") || str_ieq(suffix, "A")) {
            *slash = '\0';
        } else {
            char first[24];
            size_t n = (size_t)(slash - tmp);
            if (n >= sizeof(first)) n = sizeof(first) - 1;
            memcpy(first, tmp, n);
            first[n] = '\0';
            if (strlen(first) >= 2 && strpbrk(first, "0123456789")) {
                str_upper(base, (size_t)base_sz, first);
                return;
            }
            str_upper(base, (size_t)base_sz, suffix);
            return;
        }
    }
    str_upper(base, (size_t)base_sz, tmp);
}

static int call_matches(const char *a, const char *b) {
    if (!a || !b || !a[0] || !b[0]) return 0;
    char ba[24], bb[24];
    call_base(a, ba, sizeof(ba));
    call_base(b, bb, sizeof(bb));
    return str_ieq(ba, bb);
}

static const DxccEntry *dxcc_lookup_prefix(const char *call) {
    char primary[24];
    char tmp[24];
    str_upper(tmp, sizeof(tmp), call ? call : "");
    char *slash = strchr(tmp, '/');
    if (slash) {
        char first[24], second[24];
        size_t n = (size_t)(slash - tmp);
        if (n >= sizeof(first)) n = sizeof(first) - 1;
        memcpy(first, tmp, n); first[n] = '\0';
        snprintf(second, sizeof(second), "%s", slash + 1);
        if (str_ieq(first, "P") || str_ieq(first, "M") || str_ieq(first, "MM") ||
            str_ieq(first, "AM") || str_ieq(first, "QRP")) {
            snprintf(primary, sizeof(primary), "%s", second);
        } else {
            snprintf(primary, sizeof(primary), "%s", first);
        }
    } else {
        snprintf(primary, sizeof(primary), "%s", tmp);
    }
    int plen = (int)strlen(primary);
    for (int len = plen < 8 ? plen : 8; len >= 1; len--) {
        for (int i = 0; i < table_count(); i++) {
            if ((int)strlen(kDxcc[i].prefix) == len && strncmp(primary, kDxcc[i].prefix, (size_t)len) == 0) {
                return &kDxcc[i];
            }
        }
    }
    return NULL;
}

int grid_to_latlon(const char *grid, double *lat, double *lon) {
    char g[8];
    str_upper(g, sizeof(g), grid ? grid : "");
    if (!is_grid_token(g)) return -1;
    int flon = g[0] - 'A';
    int flat = g[1] - 'A';
    int dlon = g[2] - '0';
    int dlat = g[3] - '0';
    double lo = (double)flon * 20.0 - 180.0 + (double)dlon * 2.0;
    double la = (double)flat * 10.0 - 90.0 + (double)dlat * 1.0;
    if (strlen(g) == 6) {
        int slon = g[4] - 'A';
        int slat = g[5] - 'A';
        lo += (double)slon * (5.0 / 60.0);
        la += (double)slat * (2.5 / 60.0);
        lo += 2.5 / 60.0;
        la += 1.25 / 60.0;
    } else {
        lo += 1.0;
        la += 0.5;
    }
    if (lat) *lat = la;
    if (lon) *lon = lo;
    return 0;
}

double grid_distance_km(double lat1, double lon1, double lat2, double lon2) {
    const double R = 6371.0;
    double dlat = (lat2 - lat1) * M_PI / 180.0;
    double dlon = (lon2 - lon1) * M_PI / 180.0;
    double a = sin(dlat / 2.0) * sin(dlat / 2.0) +
               cos(lat1 * M_PI / 180.0) * cos(lat2 * M_PI / 180.0) *
               sin(dlon / 2.0) * sin(dlon / 2.0);
    double c = 2.0 * atan2(sqrt(a), sqrt(1.0 - a));
    return R * c;
}

double grid_bearing_deg(double lat1, double lon1, double lat2, double lon2) {
    double p1 = lat1 * M_PI / 180.0, p2 = lat2 * M_PI / 180.0;
    double dl = (lon2 - lon1) * M_PI / 180.0;
    double y = sin(dl) * cos(p2);
    double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
    double brg = atan2(y, x) * 180.0 / M_PI;
    if (brg < 0) brg += 360.0;
    return brg;
}

static int worked_has(char arr[][40], int count, const char *val) {
    if (!val || !val[0]) return 0;
    for (int i = 0; i < count; i++) if (str_ieq(arr[i], val)) return 1;
    return 0;
}

static int worked_has16(char arr[][16], int count, const char *val) {
    if (!val || !val[0]) return 0;
    for (int i = 0; i < count; i++) if (str_ieq(arr[i], val)) return 1;
    return 0;
}

static int worked_has8(char arr[][8], int count, const char *val) {
    if (!val || !val[0]) return 0;
    for (int i = 0; i < count; i++) if (str_ieq(arr[i], val)) return 1;
    return 0;
}

static void worked_add_call(const char *call) {
    if (!call || !call[0] || g_worked_call_n >= QSO_MAX_WORKED_CALLS) return;
    if (worked_has16(g_worked_calls, g_worked_call_n, call)) return;
    snprintf(g_worked_calls[g_worked_call_n], 16, "%.15s", call);
    g_worked_call_n++;
}

static void worked_add_grid(const char *grid) {
    if (!grid || !grid[0] || g_worked_grid_n >= QSO_MAX_WORKED_GRIDS) return;
    if (!is_grid_token(grid)) return;
    if (worked_has8(g_worked_grids, g_worked_grid_n, grid)) return;
    snprintf(g_worked_grids[g_worked_grid_n], 8, "%.7s", grid);
    g_worked_grid_n++;
}

static void worked_add_country(const char *country) {
    if (!country || !country[0] || g_worked_country_n >= QSO_MAX_WORKED_COUNTRIES) return;
    if (worked_has(g_worked_countries, g_worked_country_n, country)) return;
    snprintf(g_worked_countries[g_worked_country_n], 40, "%.39s", country);
    g_worked_country_n++;
}

static void lookup_call_internal(const char *call_in, const char *grid_in, CallLookup *out) {
    memset(out, 0, sizeof(*out));
    if (call_in) {
        str_upper(out->call, sizeof(out->call), call_in);
        call_base(call_in, out->base_call, sizeof(out->base_call));
        const DxccEntry *e = dxcc_lookup_prefix(call_in);
        if (e) {
            snprintf(out->dxcc, sizeof(out->dxcc), "%s", e->entity);
            out->cq_zone = e->cq;
            out->itu_zone = e->itu;
        } else {
            snprintf(out->dxcc, sizeof(out->dxcc), "Unknown");
        }
    }
    if (grid_in && grid_in[0]) {
        char g[8];
        str_upper(g, sizeof(g), grid_in);
        if (is_grid_token(g)) snprintf(out->grid, sizeof(out->grid), "%s", g);
    }
    out->worked_call = worked_has16(g_worked_calls, g_worked_call_n, out->base_call) ||
                       worked_has16(g_worked_calls, g_worked_call_n, out->call);
    out->worked_grid = out->grid[0] && worked_has8(g_worked_grids, g_worked_grid_n, out->grid);
    out->worked_dxcc = out->dxcc[0] && strcmp(out->dxcc, "Unknown") != 0 &&
                       worked_has(g_worked_countries, g_worked_country_n, out->dxcc);
    out->new_country = out->dxcc[0] && strcmp(out->dxcc, "Unknown") != 0 && !out->worked_dxcc;
    out->new_grid = out->grid[0] && !out->worked_grid;
    if (out->grid[0]) {
        double lat1, lon1, lat2, lon2;
        if (grid_to_latlon(g_app.grid, &lat1, &lon1) == 0 &&
            grid_to_latlon(out->grid, &lat2, &lon2) == 0) {
            out->distance_km = grid_distance_km(lat1, lon1, lat2, lon2);
            out->bearing_deg = grid_bearing_deg(lat1, lon1, lat2, lon2);
        }
    }
}

void qso_lookup_call(const char *message, const char *call, const char *grid, CallLookup *out) {
    char callbuf[16] = "", gridbuf[8] = "";
    if (call && call[0]) str_upper(callbuf, sizeof(callbuf), call);
    if (grid && grid[0]) str_upper(gridbuf, sizeof(gridbuf), grid);
    if ((!callbuf[0] || !gridbuf[0]) && message && message[0]) {
        char c2[16] = "", g2[8] = "";
        extract_station(message, c2, sizeof(c2), g2, sizeof(g2), NULL);
        if (!callbuf[0]) snprintf(callbuf, sizeof(callbuf), "%s", c2);
        if (!gridbuf[0]) snprintf(gridbuf, sizeof(gridbuf), "%s", g2);
    }
    EnterCriticalSection(&g_q.lock);
    lookup_call_internal(callbuf, gridbuf, out);
    LeaveCriticalSection(&g_q.lock);
}

static const char *stage_id(QsoStage s) {
    switch (s) {
        case QSO_CALLING_CQ: return "calling_cq";
        case QSO_SENT_REPLY: return "sent_reply";
        case QSO_SENT_REPORT: return "sent_report";
        case QSO_SENT_RREPORT: return "sent_rreport";
        case QSO_SENT_RR73: return "sent_rr73";
        case QSO_COMPLETE: return "complete";
        default: return "idle";
    }
}

static const char *stage_label(QsoStage s) {
    switch (s) {
        case QSO_CALLING_CQ: return "Calling CQ — waiting for an answer";
        case QSO_SENT_REPLY: return "Grid sent — waiting for report";
        case QSO_SENT_REPORT: return "Report sent — waiting for R-report";
        case QSO_SENT_RREPORT: return "R-report sent — waiting for RR73";
        case QSO_SENT_RR73: return "RR73 sent — waiting for 73";
        case QSO_COMPLETE: return "QSO complete — logged";
        default: return "No QSO in progress";
    }
}

static int stage_progress(QsoStage s) {
    switch (s) {
        case QSO_CALLING_CQ: return 1;
        case QSO_SENT_REPLY: return 2;
        case QSO_SENT_REPORT: return 3;
        case QSO_SENT_RREPORT: return 4;
        case QSO_SENT_RR73: return 5;
        case QSO_COMPLETE: return 6;
        default: return 0;
    }
}

static const char *band_for_mhz(double f) {
    if (f >= 1.8 && f < 2.0) return "160m";
    if (f >= 3.5 && f < 4.0) return "80m";
    if (f >= 7.0 && f < 7.3) return "40m";
    if (f >= 10.1 && f < 10.15) return "30m";
    if (f >= 14.0 && f < 14.35) return "20m";
    if (f >= 18.068 && f < 18.168) return "17m";
    if (f >= 21.0 && f < 21.45) return "15m";
    if (f >= 24.89 && f < 24.99) return "12m";
    if (f >= 28.0 && f < 29.7) return "10m";
    if (f >= 50.0 && f < 54.0) return "6m";
    if (f >= 144.0 && f < 148.0) return "2m";
    if (f >= 430.0 && f < 440.0) return "70cm";
    return "";
}

static void fmt_hms(double utc, char *out, int out_sz) {
    if (!out || out_sz <= 0) return;
    if (utc <= 0.0) { out[0] = '\0'; return; }
    sd_utc_hms(utc, out, out_sz);
}

static void adif_write_field(FILE *f, const char *key, const char *val) {
    if (!val || !val[0]) return;
    fprintf(f, "<%s:%d>%s", key, (int)strlen(val), val);
}

static void adif_record_line(const QsoRecord *r, char *out, int out_sz) {
    char buf[1024];
    int n = 0;
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<CALL:%d>%s", (int)strlen(r->call), r->call);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<QSO_DATE:8>%s", r->date);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<TIME_ON:6>%s", r->time_on);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<TIME_OFF:6>%s", r->time_off);
    if (r->band[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<BAND:%d>%s", (int)strlen(r->band), r->band);
    char freq[32];
    snprintf(freq, sizeof(freq), "%.6f", r->freq_mhz);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<FREQ:%d>%s", (int)strlen(freq), freq);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<MODE:%d>%s", (int)strlen(r->mode), r->mode);
    if (r->rst_sent[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<RST_SENT:%d>%s", (int)strlen(r->rst_sent), r->rst_sent);
    if (r->rst_rcvd[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<RST_RCVD:%d>%s", (int)strlen(r->rst_rcvd), r->rst_rcvd);
    if (r->grid[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<GRID_SQUARE:%d>%s", (int)strlen(r->grid), r->grid);
    if (r->dxcc[0] && strcmp(r->dxcc, "Unknown") != 0)
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<COUNTRY:%d>%s", (int)strlen(r->dxcc), r->dxcc);
    if (r->cq_zone > 0) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<CQZ:%d>%d", r->cq_zone >= 10 ? 2 : 1, r->cq_zone);
    if (r->itu_zone > 0) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<ITUZ:%d>%d", r->itu_zone >= 10 ? 2 : 1, r->itu_zone);
    if (g_app.callsign[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<STATION_CALLSIGN:%d>%s", (int)strlen(g_app.callsign), g_app.callsign);
    if (g_app.callsign[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<OPERATOR:%d>%s", (int)strlen(g_app.callsign), g_app.callsign);
    if (g_app.grid[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<MY_GRIDSQUARE:%d>%s", (int)strlen(g_app.grid), g_app.grid);
    if (r->contest[0] && strcmp(r->contest, "none") != 0) {
        const char *cid = str_ieq(r->contest, "fd") ? "ARRL-FIELD-DAY" : (str_ieq(r->contest, "ru") ? "ARRL-RTTY" : "CONTEST");
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<CONTEST_ID:%d>%s", (int)strlen(cid), cid);
    }
    if (r->exchange[0]) n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<SRX_STRING:%d>%s", (int)strlen(r->exchange), r->exchange);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "<EOR>\n");
    snprintf(out, (size_t)out_sz, "%s", buf);
}

static void adif_write_header(FILE *f) {
    fprintf(f, "<ADIF_VER:5>3.1.4\n<PROGRAMID:10>SignalDeck\n<PROGRAMVERSION:%d>%s\n<EOH>\n",
            (int)strlen(SD_VERSION), SD_VERSION);
}

static int adif_next_field(const char *p, char *key, int key_sz, char *val, int val_sz, const char **next) {
    key[0] = '\0';
    val[0] = '\0';
    const char *lt = strchr(p, '<');
    if (!lt) return 0;
    const char *gt = strchr(lt, '>');
    if (!gt) return 0;
    char tag[64];
    int tl = (int)(gt - lt - 1);
    if (tl >= (int)sizeof(tag)) tl = (int)sizeof(tag) - 1;
    memcpy(tag, lt + 1, (size_t)tl);
    tag[tl] = '\0';
    char *colon = strchr(tag, ':');
    int len = 0;
    if (colon) {
        *colon = '\0';
        len = atoi(colon + 1);
    }
    snprintf(key, (size_t)key_sz, "%s", tag);
    const char *v = gt + 1;
    if (len > 0) {
        if (len >= val_sz) len = val_sz - 1;
        memcpy(val, v, (size_t)len);
        val[len] = '\0';
        *next = v + len;
    } else {
        *next = v;
    }
    return 1;
}

static void qso_load_adif(void) {
    if (!g_adif_path[0]) return;
    FILE *f = fopen(g_adif_path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 8 * 1024 * 1024) { fclose(f); return; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';
    QsoRecord cur;
    memset(&cur, 0, sizeof(cur));
    int in_header = 1;
    const char *p = buf;
    while (*p) {
        char key[64], val[256];
        const char *next = p;
        if (!adif_next_field(p, key, sizeof(key), val, sizeof(val), &next)) break;
        p = next;
        if (str_ieq(key, "EOH")) { in_header = 0; continue; }
        if (str_ieq(key, "EOR")) {
            if (cur.call[0]) {
                if (!cur.dxcc[0] || !strcmp(cur.dxcc, "Unknown")) {
                    const DxccEntry *e = dxcc_lookup_prefix(cur.call);
                    if (e) snprintf(cur.dxcc, sizeof(cur.dxcc), "%s", e->entity);
                }
                worked_add_call(cur.call);
                if (cur.grid[0]) worked_add_grid(cur.grid);
                if (cur.dxcc[0] && strcmp(cur.dxcc, "Unknown") != 0) worked_add_country(cur.dxcc);
                g_log_total++;
                if (g_record_count < QSO_MAX_RECORDS) {
                    g_records[g_record_count++] = cur;
                } else {
                    memmove(&g_records[0], &g_records[1], (QSO_MAX_RECORDS - 1) * sizeof(QsoRecord));
                    g_records[QSO_MAX_RECORDS - 1] = cur;
                }
            }
            memset(&cur, 0, sizeof(cur));
            continue;
        }
        if (in_header) continue;
        if (str_ieq(key, "CALL")) snprintf(cur.call, sizeof(cur.call), "%.15s", val);
        else if (str_ieq(key, "GRID_SQUARE")) snprintf(cur.grid, sizeof(cur.grid), "%.7s", val);
        else if (str_ieq(key, "COUNTRY")) snprintf(cur.dxcc, sizeof(cur.dxcc), "%.39s", val);
        else if (str_ieq(key, "BAND")) snprintf(cur.band, sizeof(cur.band), "%.7s", val);
        else if (str_ieq(key, "MODE")) snprintf(cur.mode, sizeof(cur.mode), "%.7s", val);
        else if (str_ieq(key, "QSO_DATE")) snprintf(cur.date, sizeof(cur.date), "%.9s", val);
        else if (str_ieq(key, "TIME_ON")) snprintf(cur.time_on, sizeof(cur.time_on), "%.7s", val);
        else if (str_ieq(key, "TIME_OFF")) snprintf(cur.time_off, sizeof(cur.time_off), "%.7s", val);
        else if (str_ieq(key, "RST_SENT")) snprintf(cur.rst_sent, sizeof(cur.rst_sent), "%.7s", val);
        else if (str_ieq(key, "RST_RCVD")) snprintf(cur.rst_rcvd, sizeof(cur.rst_rcvd), "%.7s", val);
        else if (str_ieq(key, "FREQ")) cur.freq_mhz = atof(val);
        else if (str_ieq(key, "CQZ")) cur.cq_zone = atoi(val);
        else if (str_ieq(key, "ITUZ")) cur.itu_zone = atoi(val);
    }
    free(buf);
}

void qso_init(void) {
    InitializeCriticalSection(&g_q.lock);
    g_q.inited = 1;
    g_q.auto_enabled = 0;
    g_q.review_before_tx = 1;
    g_q.retry_limit = 4;
    g_q.stop_on_73 = 1;
    g_q.my_report = -10;
    g_q.tx_freq = 1000.0f;
    snprintf(g_q.contest, sizeof(g_q.contest), "none");
    g_record_count = 0;
    g_log_total = 0;
    g_worked_call_n = 0;
    g_worked_grid_n = 0;
    g_worked_country_n = 0;
    g_band_count = 0;
    g_band_head = 0;
    const char *local = getenv("LOCALAPPDATA");
    if (!local || !local[0]) local = ".";
    char dir[QSO_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s\\SignalDeck", local);
    CreateDirectoryA(dir, NULL);
    snprintf(g_adif_path, sizeof(g_adif_path), "%s\\signaldeck_qso.adi", dir);
    qso_load_adif();
}

static void qso_add_record_locked(const QsoRecord *r) {
    if (g_record_count < QSO_MAX_RECORDS) {
        g_records[g_record_count++] = *r;
    } else {
        memmove(&g_records[0], &g_records[1], (QSO_MAX_RECORDS - 1) * sizeof(QsoRecord));
        g_records[QSO_MAX_RECORDS - 1] = *r;
    }
    g_log_total++;
    g_q.log_version++;
}

static int qso_append_record(const QsoRecord *r) {
    if (!g_adif_path[0]) return -1;
    FILE *f = fopen(g_adif_path, "ab");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 0) adif_write_header(f);
    char line[1024];
    adif_record_line(r, line, sizeof(line));
    fputs(line, f);
    fclose(f);
    return 0;
}

int qso_adif_export(void) {
    if (!g_adif_path[0]) return -1;
    QsoRecord copy[QSO_MAX_RECORDS];
    int count = 0;
    EnterCriticalSection(&g_q.lock);
    count = g_record_count;
    if (count > 0) memcpy(copy, g_records, (size_t)count * sizeof(QsoRecord));
    LeaveCriticalSection(&g_q.lock);
    FILE *f = fopen(g_adif_path, "wb");
    if (!f) return -1;
    adif_write_header(f);
    for (int i = 0; i < count; i++) {
        char line[1024];
        adif_record_line(&copy[i], line, sizeof(line));
        fputs(line, f);
    }
    fclose(f);
    return count;
}

int qso_adif_read(char **out, int *out_len) {
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    FILE *f = g_adif_path[0] ? fopen(g_adif_path, "rb") : NULL;
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz < 0) sz = 0;
        char *buf = (char *)malloc((size_t)sz + 1);
        if (!buf) { fclose(f); return -1; }
        size_t rd = fread(buf, 1, (size_t)sz, f);
        fclose(f);
        buf[rd] = '\0';
        if (out) *out = buf; else free(buf);
        if (out_len) *out_len = (int)rd;
        return 0;
    }
    char tmp[256];
    int n = snprintf(tmp, sizeof(tmp), "<ADIF_VER:5>3.1.4\n<PROGRAMID:10>SignalDeck\n<PROGRAMVERSION:%d>%s\n<EOH>\n",
                     (int)strlen(SD_VERSION), SD_VERSION);
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) return -1;
    memcpy(buf, tmp, (size_t)n + 1);
    if (out) *out = buf; else free(buf);
    if (out_len) *out_len = n;
    return 0;
}

const char *qso_adif_path(void) { return g_adif_path; }

static void band_add_locked(ModeId mode, const char *text, float snr, float df, double utc) {
    char call[16] = "", grid[8] = "";
    int is_cq = 0;
    extract_station(text, call, sizeof(call), grid, sizeof(grid), &is_cq);
    if (!call[0]) return;
    CallLookup lk;
    lookup_call_internal(call, grid, &lk);
    BandSpot sp;
    memset(&sp, 0, sizeof(sp));
    snprintf(sp.call, sizeof(sp.call), "%s", call);
    snprintf(sp.grid, sizeof(sp.grid), "%s", lk.grid);
    snprintf(sp.dxcc, sizeof(sp.dxcc), "%s", lk.dxcc);
    sp.cq_zone = lk.cq_zone;
    sp.itu_zone = lk.itu_zone;
    sp.snr = snr;
    sp.df = df;
    sp.utc = utc;
    sp.is_cq = is_cq;
    sp.mode = mode;
    int idx;
    if (g_band_count < QSO_MAX_BAND) {
        idx = (g_band_head + g_band_count) % QSO_MAX_BAND;
        g_band_count++;
    } else {
        idx = g_band_head;
        g_band_head = (g_band_head + 1) % QSO_MAX_BAND;
    }
    g_band[idx] = sp;
    g_q.band_version++;
}

static void reset_active_locked(void) {
    g_q.stage = QSO_IDLE;
    g_q.active = 0;
    g_q.their_call[0] = '\0';
    g_q.their_grid[0] = '\0';
    g_q.their_dxcc[0] = '\0';
    g_q.their_cq = 0;
    g_q.their_itu = 0;
    g_q.their_worked = 0;
    g_q.new_country = 0;
    g_q.new_grid = 0;
    g_q.their_report_valid = 0;
    g_q.their_report = 0;
    g_q.their_exchange[0] = '\0';
    g_q.pending_msg[0] = '\0';
    g_q.pending_valid = 0;
    g_q.last_sent_msg[0] = '\0';
    g_q.last_tx_freq = 1000.0f;
    g_q.last_tx_slot = -1;
    g_q.last_tx_utc = 0.0;
    g_q.last_rx_utc = 0.0;
    g_q.tx_count = 0;
    g_q.retry_count = 0;
    g_q.retry_exhausted = 0;
    g_q.started_utc = 0.0;
    g_q.completed_utc = 0.0;
    g_q.last_error[0] = '\0';
    g_q.auto_block_reason[0] = '\0';
}

static void qso_fill_record_locked(QsoRecord *r, double now) {
    memset(r, 0, sizeof(*r));
    snprintf(r->call, sizeof(r->call), "%s", g_q.their_call);
    snprintf(r->grid, sizeof(r->grid), "%s", g_q.their_grid);
    snprintf(r->dxcc, sizeof(r->dxcc), "%s", g_q.their_dxcc);
    r->cq_zone = g_q.their_cq;
    r->itu_zone = g_q.their_itu;
    format_report(g_q.my_report, r->rst_sent, sizeof(r->rst_sent));
    format_report(g_q.their_report_valid ? g_q.their_report : g_q.my_report, r->rst_rcvd, sizeof(r->rst_rcvd));
    snprintf(r->band, sizeof(r->band), "%s", band_for_mhz(g_app.dial_mhz));
    r->freq_mhz = g_app.dial_mhz;
    snprintf(r->mode, sizeof(r->mode), "%s", g_app.mode == MODE_FT4 ? "FT4" : "FT8");
    time_t t = (time_t)now;
    struct tm tmv;
    gmtime_s(&tmv, &t);
    strftime(r->date, sizeof(r->date), "%Y%m%d", &tmv);
    time_t t0 = (time_t)(g_q.started_utc > 0 ? g_q.started_utc : now);
    struct tm tm0;
    gmtime_s(&tm0, &t0);
    strftime(r->time_on, sizeof(r->time_on), "%H%M%S", &tm0);
    strftime(r->time_off, sizeof(r->time_off), "%H%M%S", &tmv);
    snprintf(r->contest, sizeof(r->contest), "%s", g_q.contest);
    snprintf(r->exchange, sizeof(r->exchange), "%s", g_q.exchange);
}

static void complete_qso_locked(QsoRecord *rec, double now, int *completed) {
    *completed = 1;
    g_q.stage = QSO_COMPLETE;
    g_q.completed_utc = now;
    qso_fill_record_locked(rec, now);
    worked_add_call(rec->call);
    if (rec->grid[0]) worked_add_grid(rec->grid);
    if (rec->dxcc[0] && strcmp(rec->dxcc, "Unknown") != 0) worked_add_country(rec->dxcc);
    qso_add_record_locked(rec);
}

static void set_pending_locked(const char *msg, float freq, QsoStage stage) {
    snprintf(g_q.pending_msg, sizeof(g_q.pending_msg), "%s", msg);
    g_q.pending_freq = freq;
    g_q.pending_valid = 1;
    g_q.retry_count = 0;
    g_q.retry_exhausted = 0;
    g_q.auto_block_reason[0] = '\0';
    g_q.stage = stage;
}

static void build_cq_message(char *out, int out_sz) {
    const char *call = g_app.callsign;
    const char *grid = g_app.grid;
    if (str_ieq(g_q.contest, "fd")) snprintf(out, (size_t)out_sz, "CQ FD %s %s", call, grid);
    else if (str_ieq(g_q.contest, "ru")) snprintf(out, (size_t)out_sz, "CQ RU %s %s", call, grid);
    else if (str_ieq(g_q.contest, "test")) snprintf(out, (size_t)out_sz, "CQ TEST %s %s", call, grid);
    else snprintf(out, (size_t)out_sz, "CQ %s %s", call, grid);
}

static int contest_active(void) {
    return str_ieq(g_q.contest, "fd") || str_ieq(g_q.contest, "ru") || str_ieq(g_q.contest, "test");
}

static void build_report_msg(char *out, int out_sz, const char *their, const char *my, int report) {
    char rep[8];
    format_report(report, rep, sizeof(rep));
    snprintf(out, (size_t)out_sz, "%s %s %s", their, my, rep);
}

static void build_rreport_msg(char *out, int out_sz, const char *their, const char *my, int report) {
    char rep[8];
    format_report(report, rep, sizeof(rep));
    snprintf(out, (size_t)out_sz, "%s %s R%s", their, my, rep);
}

static void build_simple_msg(char *out, int out_sz, const char *their, const char *my, const char *tail) {
    snprintf(out, (size_t)out_sz, "%s %s %s", their, my, tail);
}

static void qso_handle_decode_locked(ModeId mode, const char *text, float snr, float dt, float df, double utc) {
    (void)dt;
    (void)df;
    if (!g_q.active || g_q.stage == QSO_IDLE || g_q.mode != mode) return;
    if (g_q.stage == QSO_COMPLETE) return;
    ParsedMsg p;
    parse_message(text, &p);
    if (!p.valid || p.is_cq || !p.has_two_calls) return;
    if (!call_matches(p.call1, g_app.callsign)) return;
    if (call_matches(p.call2, g_app.callsign)) return;
    if (g_q.their_call[0] && !call_matches(p.call2, g_q.their_call)) return;
    const char *their = g_q.their_call[0] ? g_q.their_call : p.call2;
    char my[16];
    str_upper(my, sizeof(my), g_app.callsign);
    if (!g_q.their_call[0]) {
        snprintf(g_q.their_call, sizeof(g_q.their_call), "%s", p.call2);
        if (p.has_grid) snprintf(g_q.their_grid, sizeof(g_q.their_grid), "%s", p.grid);
        CallLookup lk;
        lookup_call_internal(g_q.their_call, g_q.their_grid, &lk);
        snprintf(g_q.their_dxcc, sizeof(g_q.their_dxcc), "%s", lk.dxcc);
        g_q.their_cq = lk.cq_zone;
        g_q.their_itu = lk.itu_zone;
        g_q.their_worked = lk.worked_call ? 1 : 0;
        g_q.new_country = lk.new_country ? 1 : 0;
        g_q.new_grid = lk.new_grid ? 1 : 0;
    } else {
        if (p.has_grid && !g_q.their_grid[0]) snprintf(g_q.their_grid, sizeof(g_q.their_grid), "%s", p.grid);
    }
    g_q.last_rx_utc = utc;
    if (p.has_report) {
        g_q.their_report = p.report;
        g_q.their_report_valid = 1;
    }
    if (p.has_exchange && p.exchange[0]) snprintf(g_q.their_exchange, sizeof(g_q.their_exchange), "%s", p.exchange);
    int is_contest = contest_active();
    char next[QSO_MSG_MAX];
    char rep[8];
    format_report(g_q.my_report, rep, sizeof(rep));
    QsoRecord rec;
    int completed = 0;
    int need_tx = 0;
    QsoStage new_stage = g_q.stage;
    if (g_q.stage == QSO_CALLING_CQ) {
        if (p.has_rr73 || p.has_73) return;
        if (is_contest) {
            char ex[48];
            snprintf(ex, sizeof(ex), "%s", g_q.exchange[0] ? g_q.exchange : g_app.grid);
            snprintf(next, sizeof(next), "%s %s R %s", their, my, ex);
            new_stage = QSO_SENT_RREPORT;
            need_tx = 1;
        } else if (p.has_report) {
            build_rreport_msg(next, sizeof(next), their, my, p.report);
            new_stage = QSO_SENT_RREPORT;
            need_tx = 1;
        } else {
            build_report_msg(next, sizeof(next), their, my, g_q.my_report);
            new_stage = QSO_SENT_REPORT;
            need_tx = 1;
        }
    } else if (g_q.stage == QSO_SENT_REPLY) {
        if (p.has_rr73) {
            build_simple_msg(next, sizeof(next), their, my, "73");
            set_pending_locked(next, g_q.tx_freq, QSO_COMPLETE);
            complete_qso_locked(&rec, utc, &completed);
            need_tx = 0;
        } else if (p.has_73) {
            complete_qso_locked(&rec, utc, &completed);
        } else if (is_contest) {
            if (p.has_report || p.has_exchange || p.has_r_token || p.has_tu) {
                build_simple_msg(next, sizeof(next), their, my, "RR73");
                new_stage = QSO_SENT_RR73;
                need_tx = 1;
            }
        } else if (p.has_report) {
            build_rreport_msg(next, sizeof(next), their, my, p.report);
            new_stage = QSO_SENT_RREPORT;
            need_tx = 1;
        }
    } else if (g_q.stage == QSO_SENT_REPORT) {
        if (p.has_rr73) {
            build_simple_msg(next, sizeof(next), their, my, "73");
            set_pending_locked(next, g_q.tx_freq, QSO_COMPLETE);
            complete_qso_locked(&rec, utc, &completed);
        } else if (p.has_73 || p.has_rrr || p.has_tu) {
            complete_qso_locked(&rec, utc, &completed);
        } else if (p.has_report && p.report_r) {
            build_simple_msg(next, sizeof(next), their, my, "RR73");
            new_stage = QSO_SENT_RR73;
            need_tx = 1;
        } else if (p.has_report) {
            build_rreport_msg(next, sizeof(next), their, my, p.report);
            new_stage = QSO_SENT_RREPORT;
            need_tx = 1;
        }
    } else if (g_q.stage == QSO_SENT_RREPORT) {
        if (p.has_rr73) {
            build_simple_msg(next, sizeof(next), their, my, "73");
            set_pending_locked(next, g_q.tx_freq, QSO_COMPLETE);
            complete_qso_locked(&rec, utc, &completed);
        } else if (p.has_73 || p.has_rrr || p.has_tu) {
            complete_qso_locked(&rec, utc, &completed);
        }
    } else if (g_q.stage == QSO_SENT_RR73) {
        if (p.has_73 || p.has_rrr || p.has_tu) {
            complete_qso_locked(&rec, utc, &completed);
        } else if (p.has_rr73) {
            build_simple_msg(next, sizeof(next), their, my, "73");
            set_pending_locked(next, g_q.tx_freq, QSO_COMPLETE);
            complete_qso_locked(&rec, utc, &completed);
        }
    }
    if (need_tx) set_pending_locked(next, g_q.tx_freq, new_stage);
    if (completed) g_q.last_error[0] = '\0';
    qso_last_completed = completed;
    if (completed) qso_last_record = rec;
}

void qso_on_decode(ModeId mode, const char *text, float snr, float dt, float df, double utc) {
    if (!g_q.inited || !text || !text[0]) return;
    int completed = 0;
    QsoRecord rec;
    EnterCriticalSection(&g_q.lock);
    band_add_locked(mode, text, snr, df, utc);
    qso_last_completed = 0;
    qso_handle_decode_locked(mode, text, snr, dt, df, utc);
    completed = qso_last_completed;
    if (completed) rec = qso_last_record;
    LeaveCriticalSection(&g_q.lock);
    if (completed) {
        int rc = qso_append_record(&rec);
        char msg[256];
        snprintf(msg, sizeof(msg), "QSO logged: %s %s (%s) %s %s %.4f MHz%s",
                 rec.call, rec.grid[0] ? rec.grid : "----", rec.dxcc[0] ? rec.dxcc : "Unknown",
                 rec.mode, rec.band[0] ? rec.band : "?", rec.freq_mhz,
                 rc == 0 ? "" : " — ADIF write failed");
        app_log_add(mode, rc == 0 ? LOG_INFO : LOG_ERROR, msg, snr, dt, df, "QSO");
        server_broadcast_status();
    }
}

void qso_note_manual_tx(const char *msg, float freq) {
    if (!g_q.inited || !msg || !msg[0]) return;
    EnterCriticalSection(&g_q.lock);
    if (g_q.active && g_q.mode == g_app.mode) {
        int matches = g_q.pending_valid && str_ieq(g_q.pending_msg, msg);
        if (matches) {
            g_q.pending_valid = 0;
            g_q.pending_msg[0] = '\0';
        }
        if (matches || (g_q.stage == QSO_CALLING_CQ && str_ieq(msg, g_q.last_sent_msg))) {
            double now = sd_utc_now();
            double period = g_q.mode == MODE_FT4 ? 7.5 : 15.0;
            double into = now - floor(now / period) * period;
            int slot = (int)floor(now / period);
            g_q.last_tx_slot = into < 0.8 ? slot : slot + 1;
            g_q.last_tx_utc = now;
            g_q.last_tx_freq = freq;
            g_q.tx_count++;
            g_q.retry_count++;
            g_q.retry_exhausted = 0;
            snprintf(g_q.last_sent_msg, sizeof(g_q.last_sent_msg), "%s", msg);
        }
    }
    LeaveCriticalSection(&g_q.lock);
}

static int queue_pending_now_locked(char *err, int err_sz) {
    if (!g_q.pending_valid || !g_q.pending_msg[0]) {
        if (err) snprintf(err, (size_t)err_sz, "No queued QSO message to send");
        return -1;
    }
    if (g_app.mode != MODE_FT8 && g_app.mode != MODE_FT4) {
        if (err) snprintf(err, (size_t)err_sz, "Select FT8 or FT4 first");
        return -1;
    }
    if (g_app.mode != g_q.mode) {
        if (err) snprintf(err, (size_t)err_sz, "QSO belongs to %s; switch back or stop the QSO", mode_label(g_q.mode));
        return -1;
    }
    if (app_tx_queued() > 0) {
        if (err) snprintf(err, (size_t)err_sz, "Transmitter busy");
        return -1;
    }
    char txerr[160];
    if (app_tx_allowed(txerr, sizeof(txerr)) != 0) {
        snprintf(g_q.last_error, sizeof(g_q.last_error), "%s", txerr);
        if (err) snprintf(err, (size_t)err_sz, "%s", txerr);
        return -1;
    }
    bool is_ft4 = g_app.mode == MODE_FT4;
    char msg[QSO_MSG_MAX];
    snprintf(msg, sizeof(msg), "%s", g_q.pending_msg);
    float freq = g_q.pending_freq > 0 ? g_q.pending_freq : g_q.tx_freq;
    FloatBuf b;
    fbuf_init(&b);
    if (ftx_prepare_tx(msg, freq, is_ft4, &b) != 0) {
        fbuf_free(&b);
        snprintf(g_q.last_error, sizeof(g_q.last_error), "QSO message could not be encoded");
        if (err) snprintf(err, (size_t)err_sz, "QSO message could not be encoded");
        return -1;
    }
    double now = sd_utc_now();
    double period = is_ft4 ? 7.5 : 15.0;
    int slot = (int)floor(now / period);
    double into = now - (double)slot * period;
    int target_slot = into < 0.8 ? slot : slot + 1;
    double delay = into < 0.8 ? 0.15 : (period - into + 0.15);
    if (delay < 0.15) delay = 0.15;
    int delay_samples = (int)(delay * SR);
    if (delay_samples > 0) {
        float *sil = (float *)calloc((size_t)delay_samples, sizeof(float));
        if (sil) {
            app_tx_enqueue(sil, delay_samples);
            free(sil);
        }
    }
    app_tx_enqueue(b.data, b.len);
    fbuf_free(&b);
    g_q.pending_valid = 0;
    g_q.pending_msg[0] = '\0';
    snprintf(g_q.last_sent_msg, sizeof(g_q.last_sent_msg), "%s", msg);
    g_q.last_tx_freq = freq;
    g_q.last_tx_slot = target_slot;
    g_q.last_tx_utc = now;
    g_q.tx_count++;
    g_q.retry_count++;
    g_q.retry_exhausted = 0;
    g_q.last_error[0] = '\0';
    g_q.auto_block_reason[0] = '\0';
    app_log_add(g_app.mode, LOG_TX, msg, 0, 0, freq, is_ft4 ? "FT4" : "FT8");
    return 0;
}

int qso_start_cq(float freq, char *err, int err_sz) {
    if (err && err_sz > 0) err[0] = '\0';
    if (g_app.mode != MODE_FT8 && g_app.mode != MODE_FT4) {
        if (err) snprintf(err, (size_t)err_sz, "Select FT8 or FT4 first");
        return -1;
    }
    char txerr[160];
    if (app_tx_allowed(txerr, sizeof(txerr)) != 0) {
        if (err) snprintf(err, (size_t)err_sz, "%s", txerr);
        return -1;
    }
    if (freq < 200.0f) freq = 200.0f;
    if (freq > 2800.0f) freq = 2800.0f;
    EnterCriticalSection(&g_q.lock);
    reset_active_locked();
    g_q.active = 1;
    g_q.mode = g_app.mode;
    g_q.stage = QSO_CALLING_CQ;
    g_q.tx_freq = freq;
    g_q.started_utc = sd_utc_now();
    char msg[QSO_MSG_MAX];
    build_cq_message(msg, sizeof(msg));
    set_pending_locked(msg, freq, QSO_CALLING_CQ);
    int rc = queue_pending_now_locked(err, err_sz);
    if (rc != 0) reset_active_locked();
    LeaveCriticalSection(&g_q.lock);
    if (rc == 0) {
        char info[128];
        snprintf(info, sizeof(info), "QSO: calling CQ on %.0f Hz", freq);
        app_log_add(g_app.mode, LOG_INFO, info, 0, 0, 0, "QSO");
        server_broadcast_status();
    }
    return rc;
}

int qso_answer_cq(const char *message, const char *call, const char *grid, float freq, char *err, int err_sz) {
    if (err && err_sz > 0) err[0] = '\0';
    if (g_app.mode != MODE_FT8 && g_app.mode != MODE_FT4) {
        if (err) snprintf(err, (size_t)err_sz, "Select FT8 or FT4 first");
        return -1;
    }
    char txerr[160];
    if (app_tx_allowed(txerr, sizeof(txerr)) != 0) {
        if (err) snprintf(err, (size_t)err_sz, "%s", txerr);
        return -1;
    }
    char their[16] = "", their_grid[8] = "";
    if (call && call[0]) str_upper(their, sizeof(their), call);
    if (grid && grid[0]) str_upper(their_grid, sizeof(their_grid), grid);
    if (message && message[0]) {
        char c2[16] = "", g2[8] = "";
        extract_station(message, c2, sizeof(c2), g2, sizeof(g2), NULL);
        if (!their[0]) snprintf(their, sizeof(their), "%s", c2);
        if (!their_grid[0]) snprintf(their_grid, sizeof(their_grid), "%s", g2);
    }
    if (!their[0] || !is_callsign_token(their)) {
        if (err) snprintf(err, (size_t)err_sz, "Select a decoded CQ or station first");
        return -1;
    }
    if (freq < 200.0f) freq = 200.0f;
    if (freq > 2800.0f) freq = 2800.0f;
    char my[16];
    str_upper(my, sizeof(my), g_app.callsign);
    EnterCriticalSection(&g_q.lock);
    reset_active_locked();
    g_q.active = 1;
    g_q.mode = g_app.mode;
    g_q.stage = QSO_SENT_REPLY;
    g_q.tx_freq = freq;
    g_q.started_utc = sd_utc_now();
    snprintf(g_q.their_call, sizeof(g_q.their_call), "%s", their);
    snprintf(g_q.their_grid, sizeof(g_q.their_grid), "%s", their_grid);
    CallLookup lk;
    lookup_call_internal(g_q.their_call, g_q.their_grid, &lk);
    snprintf(g_q.their_dxcc, sizeof(g_q.their_dxcc), "%s", lk.dxcc);
    g_q.their_cq = lk.cq_zone;
    g_q.their_itu = lk.itu_zone;
    g_q.their_worked = lk.worked_call ? 1 : 0;
    g_q.new_country = lk.new_country ? 1 : 0;
    g_q.new_grid = lk.new_grid ? 1 : 0;
    char msg[QSO_MSG_MAX];
    if (contest_active()) {
        const char *ex = g_q.exchange[0] ? g_q.exchange : (g_app.grid[0] ? g_app.grid : "-10");
        snprintf(msg, sizeof(msg), "%s %s %s", their, my, ex);
    } else if (g_app.grid[0]) {
        snprintf(msg, sizeof(msg), "%s %s %s", their, my, g_app.grid);
    } else {
        build_report_msg(msg, sizeof(msg), their, my, g_q.my_report);
    }
    set_pending_locked(msg, freq, QSO_SENT_REPLY);
    int rc = queue_pending_now_locked(err, err_sz);
    if (rc != 0) reset_active_locked();
    LeaveCriticalSection(&g_q.lock);
    if (rc == 0) {
        char info[160];
        snprintf(info, sizeof(info), "QSO: answering %s%s%s on %.0f Hz", their,
                 g_q.their_dxcc[0] ? " (" : "", g_q.their_dxcc[0] ? g_q.their_dxcc : "", freq);
        if (g_q.their_dxcc[0]) snprintf(info + strlen(info), sizeof(info) - strlen(info), ")");
        app_log_add(g_app.mode, LOG_INFO, info, 0, 0, 0, "QSO");
        server_broadcast_status();
    }
    return rc;
}

int qso_approve(char *err, int err_sz) {
    if (err && err_sz > 0) err[0] = '\0';
    EnterCriticalSection(&g_q.lock);
    if (!g_q.pending_valid || !g_q.pending_msg[0]) {
        if (err) snprintf(err, (size_t)err_sz, "No queued QSO message to approve");
        LeaveCriticalSection(&g_q.lock);
        return -1;
    }
    if (g_q.retry_exhausted) {
        g_q.retry_exhausted = 0;
        g_q.retry_count = 0;
    }
    int rc = queue_pending_now_locked(err, err_sz);
    LeaveCriticalSection(&g_q.lock);
    if (rc == 0) server_broadcast_status();
    return rc;
}

void qso_stop(void) {
    if (!g_q.inited) return;
    int was_active = 0;
    ModeId m = g_app.mode;
    EnterCriticalSection(&g_q.lock);
    was_active = g_q.active;
    reset_active_locked();
    LeaveCriticalSection(&g_q.lock);
    app_tx_clear();
    if (was_active) {
        app_log_add(m, LOG_INFO, "QSO stopped", 0, 0, 0, "QSO");
        server_broadcast_status();
    }
}

void qso_on_mode_change(ModeId m) {
    if (!g_q.inited) return;
    int was_active = 0;
    ModeId old_mode = MODE_FT8;
    EnterCriticalSection(&g_q.lock);
    if (g_q.active && g_q.mode != m) {
        was_active = 1;
        old_mode = g_q.mode;
        reset_active_locked();
    }
    if (!g_q.active) g_q.mode = m;
    LeaveCriticalSection(&g_q.lock);
    if (was_active) {
        app_log_add(old_mode, LOG_INFO, "QSO stopped — mode changed", 0, 0, 0, "QSO");
    }
}

void qso_set_config(int auto_enabled, int review_before_tx, int retry_limit, int stop_on_73,
                    const char *contest, const char *exchange, int report) {
    if (!g_q.inited) return;
    EnterCriticalSection(&g_q.lock);
    g_q.auto_enabled = auto_enabled ? 1 : 0;
    g_q.review_before_tx = review_before_tx ? 1 : 0;
    if (retry_limit < 1) retry_limit = 1;
    if (retry_limit > 10) retry_limit = 10;
    g_q.retry_limit = retry_limit;
    g_q.stop_on_73 = stop_on_73 ? 1 : 0;
    if (report < -24) report = -24;
    if (report > 24) report = 24;
    g_q.my_report = report;
    if (contest) {
        if (str_ieq(contest, "fd")) snprintf(g_q.contest, sizeof(g_q.contest), "fd");
        else if (str_ieq(contest, "ru")) snprintf(g_q.contest, sizeof(g_q.contest), "ru");
        else if (str_ieq(contest, "test")) snprintf(g_q.contest, sizeof(g_q.contest), "test");
        else snprintf(g_q.contest, sizeof(g_q.contest), "none");
    }
    if (exchange) {
        char tmp[64];
        trim_copy(tmp, sizeof(tmp), exchange);
        for (char *p = tmp; *p; p++) *p = (char)toupper((unsigned char)*p);
        snprintf(g_q.exchange, sizeof(g_q.exchange), "%.31s", tmp);
    }
    if (g_q.auto_block_reason[0] && !g_q.retry_exhausted) g_q.auto_block_reason[0] = '\0';
    LeaveCriticalSection(&g_q.lock);
}

void qso_get_config(int *auto_enabled, int *review_before_tx, int *retry_limit, int *stop_on_73,
                    char *contest, int contest_sz, char *exchange, int exchange_sz, int *report) {
    if (!g_q.inited) return;
    EnterCriticalSection(&g_q.lock);
    if (auto_enabled) *auto_enabled = g_q.auto_enabled;
    if (review_before_tx) *review_before_tx = g_q.review_before_tx;
    if (retry_limit) *retry_limit = g_q.retry_limit;
    if (stop_on_73) *stop_on_73 = g_q.stop_on_73;
    if (contest && contest_sz > 0) snprintf(contest, (size_t)contest_sz, "%s", g_q.contest);
    if (exchange && exchange_sz > 0) snprintf(exchange, (size_t)exchange_sz, "%s", g_q.exchange);
    if (report) *report = g_q.my_report;
    LeaveCriticalSection(&g_q.lock);
}

void qso_tick(double now) {
    if (!g_q.inited) return;
    if (g_app.mode != MODE_FT8 && g_app.mode != MODE_FT4) return;
    int log_tx = 0, log_block = 0;
    char txmsg[QSO_MSG_MAX] = "";
    char blockmsg[192] = "";
    float txfreq = 1000.0f;
    EnterCriticalSection(&g_q.lock);
    if (!g_q.active || g_q.mode != g_app.mode || g_q.stage == QSO_IDLE) {
        LeaveCriticalSection(&g_q.lock);
        return;
    }
    double period = g_q.mode == MODE_FT4 ? 7.5 : 15.0;
    int slot = (int)floor(now / period);
    double into = now - (double)slot * period;
    double fin = ftx_last_finalized_utc();
    int last_fin_idx = fin >= 0.0 ? (int)floor(fin / period + 0.001) : -1;
    if (g_q.auto_enabled) {
        if (!g_q.pending_valid && g_q.last_sent_msg[0] && g_q.stage != QSO_COMPLETE &&
            slot > g_q.last_tx_slot && last_fin_idx >= g_q.last_tx_slot) {
            if (g_q.retry_limit > 0 && g_q.retry_count >= g_q.retry_limit) {
                g_q.retry_exhausted = 1;
                snprintf(g_q.pending_msg, sizeof(g_q.pending_msg), "%s", g_q.last_sent_msg);
                g_q.pending_freq = g_q.last_tx_freq;
                g_q.pending_valid = 1;
                if (!str_ieq(g_q.auto_block_reason, "Retry limit reached")) {
                    snprintf(g_q.auto_block_reason, sizeof(g_q.auto_block_reason), "Retry limit reached");
                    snprintf(blockmsg, sizeof(blockmsg), "QSO auto-sequencer stopped: retry limit (%d) reached", g_q.retry_limit);
                    log_block = 1;
                }
            } else {
                snprintf(g_q.pending_msg, sizeof(g_q.pending_msg), "%s", g_q.last_sent_msg);
                g_q.pending_freq = g_q.last_tx_freq;
                g_q.pending_valid = 1;
            }
        }
        if (g_q.pending_valid && !g_q.review_before_tx && !g_q.retry_exhausted) {
            if (slot > g_q.last_tx_slot) {
                if (app_tx_queued() > 0) {
                    /* wait until the current transmission finishes */
                } else {
                    char txerr[160] = "";
                    if (app_tx_allowed(txerr, sizeof(txerr)) != 0) {
                        if (!str_ieq(g_q.auto_block_reason, txerr)) {
                            snprintf(g_q.auto_block_reason, sizeof(g_q.auto_block_reason), "%s", txerr);
                            snprintf(g_q.last_error, sizeof(g_q.last_error), "%s", txerr);
                            snprintf(blockmsg, sizeof(blockmsg), "QSO auto-sequencer waiting: %s", txerr);
                            log_block = 1;
                        }
                    } else {
                        if (queue_pending_now_locked(NULL, 0) == 0) {
                            log_tx = 1;
                            snprintf(txmsg, sizeof(txmsg), "%s", g_q.last_sent_msg);
                            txfreq = g_q.last_tx_freq;
                            if (g_q.stage == QSO_COMPLETE && g_q.stop_on_73) {
                                /* final 73 queued; stop here */
                            }
                        }
                    }
                }
            }
        }
    }
    LeaveCriticalSection(&g_q.lock);
    if (log_tx) {
        (void)txfreq;
        server_broadcast_status();
    }
    if (log_block) {
        app_log_add(g_app.mode, LOG_INFO, blockmsg, 0, 0, 0, "QSO");
    }
}

int qso_validate_message(const char *message, MsgValidation *out) {
    memset(out, 0, sizeof(*out));
    if (!message || !message[0]) {
        out->ok = 0;
        snprintf(out->type, sizeof(out->type), "Empty");
        snprintf(out->error, sizeof(out->error), "Enter a message");
        return -1;
    }
    ParsedMsg p;
    parse_message(message, &p);
    int rc = ftx_check_message(message);
    out->ok = rc == 0 ? 1 : 0;
    if (rc != 0) {
        switch (rc) {
            case 1: snprintf(out->error, sizeof(out->error), "Invalid first callsign"); break;
            case 2: snprintf(out->error, sizeof(out->error), "Invalid second callsign"); break;
            case 3: snprintf(out->error, sizeof(out->error), "Invalid suffix / modifier"); break;
            case 4: snprintf(out->error, sizeof(out->error), "Invalid grid square"); break;
            case 5: snprintf(out->error, sizeof(out->error), "Unsupported message type or format"); break;
            default: snprintf(out->error, sizeof(out->error), "Message cannot be encoded for FT8/FT4"); break;
        }
    }
    if (p.is_cq) snprintf(out->type, sizeof(out->type), "CQ call");
    else if (p.has_two_calls && (p.has_exchange || p.has_r_token || p.has_tu)) snprintf(out->type, sizeof(out->type), "Contest exchange");
    else if (p.has_two_calls) snprintf(out->type, sizeof(out->type), "Standard QSO message");
    else if (p.token_count == 1 && strlen(p.tokens[0]) <= 13) snprintf(out->type, sizeof(out->type), "Free text");
    else if (p.token_count > 0) snprintf(out->type, sizeof(out->type), "Free text / non-standard");
    else snprintf(out->type, sizeof(out->type), "Unknown");
    for (int i = 0; i < p.token_count && out->token_count < MSG_VALIDATION_TOKENS; i++) {
        const char *tok = p.tokens[i];
        MsgTokenInfo *ti = &out->tokens[out->token_count];
        snprintf(ti->text, sizeof(ti->text), "%s", tok);
        if (str_ieq(tok, "CQ")) {
            snprintf(ti->kind, sizeof(ti->kind), "Keyword");
            snprintf(ti->explain, sizeof(ti->explain), "Calling any station");
        } else if (str_ieq(tok, "TEST") || str_ieq(tok, "FD") || str_ieq(tok, "RU")) {
            snprintf(ti->kind, sizeof(ti->kind), "Contest CQ");
            snprintf(ti->explain, sizeof(ti->explain), "%s contest CQ modifier", tok);
        } else if (str_ieq(tok, "RR73")) {
            snprintf(ti->kind, sizeof(ti->kind), "Closing");
            snprintf(ti->explain, sizeof(ti->explain), "Final acknowledgement — expect 73 next");
        } else if (str_ieq(tok, "RRR")) {
            snprintf(ti->kind, sizeof(ti->kind), "Closing");
            snprintf(ti->explain, sizeof(ti->explain), "Roger roger roger — contest acknowledgement");
        } else if (str_ieq(tok, "73")) {
            snprintf(ti->kind, sizeof(ti->kind), "Closing");
            snprintf(ti->explain, sizeof(ti->explain), "Best regards — QSO complete");
        } else if (str_ieq(tok, "TU")) {
            snprintf(ti->kind, sizeof(ti->kind), "Closing");
            snprintf(ti->explain, sizeof(ti->explain), "Thank you / contest acknowledgement");
        } else if (str_ieq(tok, "R")) {
            snprintf(ti->kind, sizeof(ti->kind), "Roger");
            snprintf(ti->explain, sizeof(ti->explain), "Roger — contest exchange prefix");
        } else if (is_grid_token(tok)) {
            snprintf(ti->kind, sizeof(ti->kind), "Grid");
            snprintf(ti->explain, sizeof(ti->explain), "Maidenhead locator %s", tok);
        } else if (is_callsign_token(tok)) {
            CallLookup lk;
            lookup_call_internal(tok, NULL, &lk);
            snprintf(ti->kind, sizeof(ti->kind), "Callsign");
            if (str_ieq(tok, g_app.callsign)) snprintf(ti->explain, sizeof(ti->explain), "Your callsign");
            else if (lk.dxcc[0] && strcmp(lk.dxcc, "Unknown") != 0)
                snprintf(ti->explain, sizeof(ti->explain), "Callsign — %s (CQ %d, ITU %d)", lk.dxcc, lk.cq_zone, lk.itu_zone);
            else snprintf(ti->explain, sizeof(ti->explain), "Callsign (unknown prefix)");
        } else {
            int rv = 0, isr = 0;
            if (parse_report_token(tok, &rv, &isr)) {
                snprintf(ti->kind, sizeof(ti->kind), "Report");
                if (isr) snprintf(ti->explain, sizeof(ti->explain), "R-prefixed signal report %s dB (confirmation)", tok);
                else snprintf(ti->explain, sizeof(ti->explain), "Signal report %d dB", rv);
            } else {
                snprintf(ti->kind, sizeof(ti->kind), "Exchange/text");
                snprintf(ti->explain, sizeof(ti->explain), "Contest exchange or free-text token");
            }
        }
        out->token_count++;
    }
    return out->ok ? 0 : -1;
}

cJSON *qso_build_lookup_json(const CallLookup *lk) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddStringToObject(o, "call", lk->call);
    cJSON_AddStringToObject(o, "base_call", lk->base_call);
    cJSON_AddStringToObject(o, "dxcc", lk->dxcc);
    cJSON_AddNumberToObject(o, "cq_zone", lk->cq_zone);
    cJSON_AddNumberToObject(o, "itu_zone", lk->itu_zone);
    cJSON_AddStringToObject(o, "grid", lk->grid);
    cJSON_AddBoolToObject(o, "worked_call", lk->worked_call);
    cJSON_AddBoolToObject(o, "worked_grid", lk->worked_grid);
    cJSON_AddBoolToObject(o, "worked_dxcc", lk->worked_dxcc);
    cJSON_AddBoolToObject(o, "new_country", lk->new_country);
    cJSON_AddBoolToObject(o, "new_grid", lk->new_grid);
    cJSON_AddNumberToObject(o, "distance_km", lk->distance_km);
    cJSON_AddNumberToObject(o, "bearing_deg", lk->bearing_deg);
    return o;
}

cJSON *qso_build_validation_json(const MsgValidation *v) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", v->ok);
    cJSON_AddStringToObject(o, "type", v->type);
    cJSON_AddStringToObject(o, "error", v->error);
    cJSON *arr = cJSON_CreateArray();
    for (int i = 0; i < v->token_count; i++) {
        cJSON *t = cJSON_CreateObject();
        cJSON_AddStringToObject(t, "text", v->tokens[i].text);
        cJSON_AddStringToObject(t, "kind", v->tokens[i].kind);
        cJSON_AddStringToObject(t, "explain", v->tokens[i].explain);
        cJSON_AddItemToArray(arr, t);
    }
    cJSON_AddItemToObject(o, "tokens", arr);
    return o;
}

cJSON *qso_build_json(void) {
    cJSON *o = cJSON_CreateObject();
    if (!g_q.inited) return o;
    EnterCriticalSection(&g_q.lock);
    cJSON_AddStringToObject(o, "stage", stage_id(g_q.stage));
    cJSON_AddStringToObject(o, "stage_label", stage_label(g_q.stage));
    cJSON_AddBoolToObject(o, "active", g_q.active);
    cJSON_AddNumberToObject(o, "progress", stage_progress(g_q.stage));
    cJSON_AddStringToObject(o, "mode", mode_id(g_q.mode));
    cJSON_AddStringToObject(o, "their_call", g_q.their_call);
    cJSON_AddStringToObject(o, "their_grid", g_q.their_grid);
    cJSON_AddStringToObject(o, "their_dxcc", g_q.their_dxcc);
    cJSON_AddNumberToObject(o, "their_cq_zone", g_q.their_cq);
    cJSON_AddNumberToObject(o, "their_itu_zone", g_q.their_itu);
    cJSON_AddBoolToObject(o, "their_worked", g_q.their_worked);
    cJSON_AddBoolToObject(o, "new_country", g_q.new_country);
    cJSON_AddBoolToObject(o, "new_grid", g_q.new_grid);
    cJSON_AddNumberToObject(o, "their_report", g_q.their_report_valid ? g_q.their_report : 0);
    cJSON_AddBoolToObject(o, "their_report_valid", g_q.their_report_valid);
    cJSON_AddNumberToObject(o, "my_report", g_q.my_report);
    cJSON_AddStringToObject(o, "their_exchange", g_q.their_exchange);
    cJSON_AddNumberToObject(o, "tx_count", g_q.tx_count);
    cJSON_AddNumberToObject(o, "retry_count", g_q.retry_count);
    cJSON_AddNumberToObject(o, "retry_limit", g_q.retry_limit);
    cJSON_AddStringToObject(o, "last_tx", g_q.last_sent_msg);
    char hms[16];
    fmt_hms(g_q.last_tx_utc, hms, sizeof(hms));
    cJSON_AddStringToObject(o, "last_tx_utc", hms);
    fmt_hms(g_q.last_rx_utc, hms, sizeof(hms));
    cJSON_AddStringToObject(o, "last_rx_utc", hms);
    fmt_hms(g_q.started_utc, hms, sizeof(hms));
    cJSON_AddStringToObject(o, "started_utc", hms);
    fmt_hms(g_q.completed_utc, hms, sizeof(hms));
    cJSON_AddStringToObject(o, "completed_utc", hms);
    cJSON_AddStringToObject(o, "pending_msg", g_q.pending_valid ? g_q.pending_msg : "");
    cJSON_AddNumberToObject(o, "pending_freq", g_q.pending_freq);
    cJSON_AddBoolToObject(o, "pending", g_q.pending_valid);
    cJSON_AddStringToObject(o, "last_error", g_q.last_error);
    cJSON_AddStringToObject(o, "auto_block", g_q.auto_block_reason);
    cJSON_AddBoolToObject(o, "retry_exhausted", g_q.retry_exhausted);
    cJSON_AddBoolToObject(o, "auto", g_q.auto_enabled);
    cJSON_AddBoolToObject(o, "review", g_q.review_before_tx);
    cJSON_AddBoolToObject(o, "stop_on_73", g_q.stop_on_73);
    cJSON_AddStringToObject(o, "contest", g_q.contest);
    cJSON_AddStringToObject(o, "exchange", g_q.exchange);
    cJSON_AddNumberToObject(o, "report", g_q.my_report);
    cJSON_AddNumberToObject(o, "tx_freq", g_q.tx_freq);
    cJSON_AddStringToObject(o, "band", band_for_mhz(g_app.dial_mhz));
    cJSON_AddNumberToObject(o, "freq_mhz", g_app.dial_mhz);
    double dist_km = 0.0, brg_deg = 0.0;
    if (g_q.their_grid[0]) {
        double lat1, lon1, lat2, lon2;
        if (grid_to_latlon(g_app.grid, &lat1, &lon1) == 0 &&
            grid_to_latlon(g_q.their_grid, &lat2, &lon2) == 0) {
            dist_km = grid_distance_km(lat1, lon1, lat2, lon2);
            brg_deg = grid_bearing_deg(lat1, lon1, lat2, lon2);
        }
    }
    cJSON_AddNumberToObject(o, "distance_km", dist_km);
    cJSON_AddNumberToObject(o, "bearing_deg", brg_deg);
    cJSON_AddNumberToObject(o, "log_count", g_log_total);
    cJSON_AddNumberToObject(o, "log_version", g_q.log_version);
    cJSON_AddNumberToObject(o, "band_version", g_q.band_version);
    cJSON_AddNumberToObject(o, "worked_calls", g_worked_call_n);
    cJSON_AddNumberToObject(o, "worked_grids", g_worked_grid_n);
    cJSON_AddNumberToObject(o, "worked_countries", g_worked_country_n);
    cJSON_AddStringToObject(o, "adif_path", g_adif_path);
    cJSON *recent = cJSON_CreateArray();
    int start = g_record_count > 5 ? g_record_count - 5 : 0;
    for (int i = start; i < g_record_count; i++) {
        QsoRecord *r = &g_records[i];
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "call", r->call);
        cJSON_AddStringToObject(item, "grid", r->grid);
        cJSON_AddStringToObject(item, "dxcc", r->dxcc);
        cJSON_AddStringToObject(item, "band", r->band);
        cJSON_AddStringToObject(item, "mode", r->mode);
        cJSON_AddNumberToObject(item, "freq_mhz", r->freq_mhz);
        cJSON_AddStringToObject(item, "date", r->date);
        cJSON_AddStringToObject(item, "time_on", r->time_on);
        cJSON_AddStringToObject(item, "time_off", r->time_off);
        cJSON_AddStringToObject(item, "rst_sent", r->rst_sent);
        cJSON_AddStringToObject(item, "rst_rcvd", r->rst_rcvd);
        cJSON_AddItemToArray(recent, item);
    }
    LeaveCriticalSection(&g_q.lock);
    cJSON_AddItemToObject(o, "recent", recent);
    return o;
}

cJSON *qso_build_band_json(void) {
    cJSON *o = cJSON_CreateObject();
    if (!g_q.inited) return o;
    ModeId cur = g_app.mode;
    double period = cur == MODE_FT4 ? 7.5 : 15.0;
    typedef struct {
        char dxcc[40];
        char grid[8];
        int count;
        int cq_count;
        float best_snr;
        double last_utc;
        char calls[8][16];
        int call_n;
    } Group;
    Group groups[16];
    int group_n = 0;
    typedef struct {
        int slot;
        double utc;
        char calls[8][16];
        int call_n;
    } SlotRow;
    SlotRow slots[8];
    int slot_n = 0;
    EnterCriticalSection(&g_q.lock);
    int count = g_band_count;
    for (int i = 0; i < count; i++) {
        int idx = (g_band_head + i) % QSO_MAX_BAND;
        BandSpot *sp = &g_band[idx];
        if (sp->mode != cur) continue;
        int gi = -1;
        for (int g = 0; g < group_n; g++) {
            if (str_ieq(groups[g].dxcc, sp->dxcc) && str_ieq(groups[g].grid, sp->grid)) { gi = g; break; }
        }
        if (gi < 0) {
            if (group_n < 16) {
                gi = group_n++;
                memset(&groups[gi], 0, sizeof(Group));
                snprintf(groups[gi].dxcc, sizeof(groups[gi].dxcc), "%s", sp->dxcc);
                snprintf(groups[gi].grid, sizeof(groups[gi].grid), "%s", sp->grid);
                groups[gi].best_snr = sp->snr;
            } else {
                continue;
            }
        }
        Group *g = &groups[gi];
        g->count++;
        if (sp->is_cq) g->cq_count++;
        if (sp->snr > g->best_snr) g->best_snr = sp->snr;
        if (sp->utc > g->last_utc) g->last_utc = sp->utc;
        int found = 0;
        for (int c = 0; c < g->call_n; c++) if (str_ieq(g->calls[c], sp->call)) { found = 1; break; }
        if (!found && g->call_n < 8) snprintf(g->calls[g->call_n++], 16, "%s", sp->call);
        int slot = (int)floor(sp->utc / period);
        int si = -1;
        for (int s = 0; s < slot_n; s++) if (slots[s].slot == slot) { si = s; break; }
        if (si < 0) {
            if (slot_n < 8) {
                si = slot_n++;
                memset(&slots[si], 0, sizeof(SlotRow));
                slots[si].slot = slot;
                slots[si].utc = (double)slot * period;
            } else {
                int oldest = 0;
                for (int s = 1; s < slot_n; s++) if (slots[s].slot < slots[oldest].slot) oldest = s;
                if (slot > slots[oldest].slot) {
                    si = oldest;
                    memset(&slots[si], 0, sizeof(SlotRow));
                    slots[si].slot = slot;
                    slots[si].utc = (double)slot * period;
                } else continue;
            }
        }
        SlotRow *sr = &slots[si];
        int cfound = 0;
        for (int c = 0; c < sr->call_n; c++) if (str_ieq(sr->calls[c], sp->call)) { cfound = 1; break; }
        if (!cfound && sr->call_n < 8) snprintf(sr->calls[sr->call_n++], 16, "%s", sp->call);
    }
    int band_version = g_q.band_version;
    LeaveCriticalSection(&g_q.lock);
    cJSON_AddStringToObject(o, "mode", mode_id(cur));
    cJSON_AddNumberToObject(o, "version", band_version);
    cJSON *garr = cJSON_CreateArray();
    for (int i = 0; i < group_n; i++) {
        for (int j = i + 1; j < group_n; j++) {
            if (groups[j].last_utc > groups[i].last_utc) {
                Group tmp = groups[i]; groups[i] = groups[j]; groups[j] = tmp;
            }
        }
    }
    for (int i = 0; i < group_n && i < 12; i++) {
        cJSON *g = cJSON_CreateObject();
        cJSON_AddStringToObject(g, "dxcc", groups[i].dxcc);
        cJSON_AddStringToObject(g, "grid", groups[i].grid);
        cJSON_AddNumberToObject(g, "count", groups[i].count);
        cJSON_AddNumberToObject(g, "cq_count", groups[i].cq_count);
        cJSON_AddNumberToObject(g, "best_snr", groups[i].best_snr);
        char hms[16];
        fmt_hms(groups[i].last_utc, hms, sizeof(hms));
        cJSON_AddStringToObject(g, "last_utc", hms);
        cJSON *calls = cJSON_CreateArray();
        for (int c = 0; c < groups[i].call_n; c++) cJSON_AddItemToArray(calls, cJSON_CreateString(groups[i].calls[c]));
        cJSON_AddItemToObject(g, "calls", calls);
        cJSON_AddItemToArray(garr, g);
    }
    cJSON_AddItemToObject(o, "groups", garr);
    cJSON *sarr = cJSON_CreateArray();
    for (int i = 0; i < slot_n; i++) {
        for (int j = i + 1; j < slot_n; j++) {
            if (slots[j].slot > slots[i].slot) { SlotRow tmp = slots[i]; slots[i] = slots[j]; slots[j] = tmp; }
        }
    }
    for (int i = 0; i < slot_n; i++) {
        cJSON *s = cJSON_CreateObject();
        char hms[16];
        fmt_hms(slots[i].utc, hms, sizeof(hms));
        cJSON_AddStringToObject(s, "utc", hms);
        cJSON *calls = cJSON_CreateArray();
        for (int c = 0; c < slots[i].call_n; c++) cJSON_AddItemToArray(calls, cJSON_CreateString(slots[i].calls[c]));
        cJSON_AddItemToObject(s, "calls", calls);
        cJSON_AddItemToArray(sarr, s);
    }
    cJSON_AddItemToObject(o, "slots", sarr);
    return o;
}
