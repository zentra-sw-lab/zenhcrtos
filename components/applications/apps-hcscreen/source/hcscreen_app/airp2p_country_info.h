#ifndef __AIRP2P_COUNTRY_CODE_H__
#define __AIRP2P_COUNTRY_CODE_H__

typedef struct
{
    unsigned char region_code[4];
    int airp2p_ch;
}airp2p_region_info_t;

static airp2p_region_info_t g_airp2p_region_list[] = 
{
    {"AF", 149}, // Afghanistan
    {"AE", 149}, // United Arab Emirates
    {"OM", 149}, // Oman
    {"AZ", 149}, // Azerbaijan
    {"PK", 149}, // Pakistan
    {"BH", 149}, // Bahrain
    {"BT", 149}, // Bhutan
    {"KP", 149}, // North Korea
    {"TL", 149}, // Timor-Leste
    {"PH", 149}, // Philippines
    {"KZ", 149}, // Kazakhstan
    {"KR", 149}, // Korea, Republic of
    {"KH", 149}, // Cambodia
    {"QA", 149}, // Qatar
    {"KW", 149}, // Kuwait
    {"LA", 149}, // Lao People's Democratic Republic
    {"LB", 149}, // Lebanon
    {"MV", 149}, // Maldives
    {"MY", 149}, // Malaysia
    {"MN", 149}, // Mongolia
    {"BD", 149}, // Bangladesh
    {"MM", 149}, // Myanmar
    {"NP", 149}, // Nepal
    {"JP", 44}, // Japan
    {"LK", 149}, // Sri Lanka
    {"TH", 149}, // Thailand
    {"TR", 149}, // Turkey
    {"BN", 149}, // Brunei Darussalam
    {"UZ", 149}, // Uzbekistan
    {"SG", 149}, // Singapore
    {"SY", 149}, // Syrian Arab Republic
    {"AM", 149}, // Armenia
    {"YE", 149}, // Yemen
    {"IQ", 149}, // Iraq
    {"IR", 149}, // Iran, Islamic Republic of
    {"IL", 149}, // Israel
    {"IN", 149}, // India
    {"ID", 149}, // Indonesia
    {"JO", 149}, // Jordan
    {"VN", 149}, // Vietnam
    {"CN", 149}, // China
    {"TW", 149}, // Taiwan, Province of China
    {"HK", 149}, // Hong Kong
    {"MO", 149}, // Macao

    {"AL", 44}, // Albania
    {"AM", 44}, // Armenia
    {"AT", 44}, // Austria
    {"AZ", 44}, // Azerbaijan
    {"BA", 44}, // Bosnia and Herzegovina
    {"BE", 44}, // Belgium
    {"BG", 44}, // Bulgaria
    {"BY", 44}, // Belarus
    {"CH", 44}, // Switzerland
    {"CY", 44}, // Cyprus
    {"CZ", 44}, // Czech Republic
    {"DE", 44}, // Germany
    {"DK", 44}, // Denmark
    {"EE", 44}, // Estonia
    {"EL", 44}, // Greece
    {"ES", 44}, // Spain
    {"FI", 44}, // Finland
    {"FR", 44}, // France
    {"GE", 44}, // Georgia
    {"HR", 44}, // Croatia
    {"HU", 44}, // Hungary
    {"IE", 44}, // Ireland
    {"IS", 44}, // Iceland
    {"IT", 44}, // Italy
    {"LI", 44}, // Liechtenstein
    {"LT", 44}, // Lithuania
    {"LU", 44}, // Luxembourg
    {"LV", 44}, // Latvia
    {"MD", 44}, // Moldova
    {"ME", 44}, // Montenegro
    {"MK", 44}, // North Macedonia
    {"MT", 44}, // Malta
    {"NL", 44}, // Netherlands
    {"NO", 44}, // Norway
    {"PL", 44}, // Poland
    {"PT", 44}, // Portugal
    {"RO", 44}, // Romania
    {"RS", 44}, // Serbia
    {"RU", 44}, // Russian Federation
    {"SE", 44}, // Sweden
    {"SI", 44}, // Slovenia
    {"SK", 44}, // Slovakia
    {"TR", 44}, // Turkey
    {"UA", 44}, // Ukraine
    {"UK", 44}, // United Kingdom

    {"AR", 149}, // Argentina
    {"BO", 149}, // Bolivia
    {"BR", 149}, // Brazil
    {"CL", 149}, // Chile
    {"CO", 149}, // Colombia
    {"EC", 149}, // Ecuador
    {"GY", 149}, // Guyana
    {"PY", 149}, // Paraguay
    {"PE", 149}, // Peru
    {"SR", 149}, // Suriname
    {"UY", 149}, // Uruguay
    {"VE", 149}, // Venezuela

    {"US", 149}, // United States
    {"CA", 149}, // Canada
    {"MX", 149}, // Mexico
    {"BS", 149}, // Bahamas
    {"CU", 149}, // Cuba
    {"JM", 149}, // Jamaica
    {"HT", 149}, // Haiti
    {"DO", 149}, // Dominican Republic
    {"BZ", 149}, // Belize
    {"CR", 149}, // Costa Rica
    {"SV", 149}, // El Salvador
    {"GT", 149}, // Guatemala
    {"HN", 149}, // Honduras
    {"NI", 149}, // Nicaragua
    {"PA", 149}, // Panama

    {"AU", 149}, // Australia
    {"NZ", 149}, // New Zealand
    {"FJ", 149}, // Fiji
    {"PG", 149}, // Papua New Guinea
    {"SB", 149}, // Solomon Islands
    {"VU", 149}, // Vanuatu
    {"WS", 149}, // Samoa
    {"KI", 149}, // Kiribati
    {"FM", 149}, // Micronesia, Federated States of
    {"MH", 149}, // Marshall Islands
    {"PW", 149}, // Palau
    {"NR", 149}, // Nauru
    {"TV", 149}, // Tuvalu
    {"TO", 149}, // Tonga
    {"CK", 149}, // Cook Islands
    {"NU", 149}, // Niue

    {"DZ", 149}, // Algeria
    {"AO", 149}, // Angola
    {"BJ", 149}, // Benin
    {"BW", 149}, // Botswana
    {"BF", 149}, // Burkina Faso
    {"BI", 149}, // Burundi
    {"CM", 149}, // Cameroon
    {"CV", 149}, // Cape Verde
    {"CF", 149}, // Central African Republic
    {"TD", 149}, // Chad
    {"KM", 149}, // Comoros
    {"CG", 149}, // Congo
    {"CD", 149}, // Congo, The Democratic Republic of the
    {"CI", 149}, // Cote d'Ivoire
    {"DJ", 149}, // Djibouti
    {"EG", 149}, // Egypt
    {"GQ", 149}, // Equatorial Guinea
    {"ER", 149}, // Eritrea
    {"ET", 149}, // Ethiopia
    {"GA", 149}, // Gabon
    {"GM", 149}, // Gambia
    {"GH", 149}, // Ghana
    {"GN", 149}, // Guinea
    {"GW", 149}, // Guinea-Bissau
    {"KE", 149}, // Kenya
    {"LS", 149}, // Lesotho
    {"LR", 149}, // Liberia
    {"LY", 149}, // Libya
    {"MG", 149}, // Madagascar
    {"MW", 149}, // Malawi
    {"ML", 149}, // Mali
    {"MR", 149}, // Mauritania
    {"MU", 149}, // Mauritius
    {"MA", 149}, // Morocco
    {"MZ", 149}, // Mozambique
    {"NA", 149}, // Namibia
    {"NE", 149}, // Niger
    {"NG", 149}, // Nigeria
    {"RW", 149}, // Rwanda
    {"ST", 149}, // Sao Tome and Principe
    {"SN", 149}, // Senegal
    {"SC", 149}, // Seychelles
    {"SL", 149}, // Sierra Leone
    {"SO", 149}, // Somalia
    {"ZA", 149}, // South Africa
    {"SS", 149}, // South Sudan
    {"SD", 149}, // Sudan
    {"SZ", 149}, // Swaziland
    {"TZ", 149}, // Tanzania
    {"TG", 149}, // Togo
    {"TN", 149}, // Tunisia
    {"UG", 149}, // Uganda
    {"ZM", 149}, // Zambia
    {"ZW", 149}, // Zimbabwe
    {"AQ", 149}  // Antarctica
};

#endif
