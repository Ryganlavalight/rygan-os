// Texts that aren't written in UTF-8. Many older websites, and some things at home, use one of the ways that came before it.
#define _GNU_SOURCE
#include "dom.h"
#include <strings.h>

// Each of them: its name, what else it's called, and the letters that its upper 128 signs stand for, or only the last 96 if there's
// nothing to see in front of those. That's the list that all browsers go by. With is_wide, a letter often takes two signs.
// shortcut: for Chinese, Japanese and Korean, those are only signs for an unknown letter. They need tables once RYGAN has such letters
static const struct { const char *name, *others, *letters; int is_wide; } encodings[] = {  // the first ones in the order of page.h
    { "UTF-8", "unicode-1-1-utf-8 unicode11utf8 unicode20utf8 utf8 x-unicode20utf8", NULL, 0 },
    { "UTF-16LE", "csunicode iso-10646-ucs-2 ucs-2 unicode unicodefeff utf-16", NULL, 0 },
    { "UTF-16BE", "unicodefffe", NULL, 0 },
    { "replacement", "csiso2022kr hz-gb-2312 iso-2022-cn iso-2022-cn-ext iso-2022-kr", NULL, 0 },
    { "x-user-defined", "", NULL, 0 },
    { "windows-1252", "ansi_x3.4-1968 ascii cp1252 cp819 csisolatin1 ibm819 iso-8859-1 iso-ir-100 iso8859-1 iso88591 iso_8859-1 iso_8859-1:1987 l1 latin1 us-ascii x-cp1252",
      "€\302\201‚ƒ„…†‡ˆ‰Š‹Œ\302\215Ž\302\217\302\220‘’“”•–—˜™š›œ\302\235žŸ\u00a0¡¢£¤¥¦§¨©ª«¬\u00ad®¯°±²³´µ¶·¸¹º»¼½¾¿ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞßàáâãäåæçè"
      "éêëìíîïðñòóôõö÷øùúûüýþÿ", 0 },
    { "IBM866", "866 cp866 csibm866",
      "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдежзийклмноп░▒▓│┤╡╢╖╕╣║╗╝╜╛┐└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀рстуфхцчшщъыьэюяЁёЄєЇїЎў°∙·√№¤■\u00a0", 0 },
    { "ISO-8859-2", "csisolatin2 iso-ir-101 iso8859-2 iso88592 iso_8859-2 iso_8859-2:1987 l2 latin2",
      "\u00a0Ą˘Ł¤ĽŚ§¨ŠŞŤŹ\u00adŽŻ°ą˛ł´ľśˇ¸šşťź˝žżŔÁÂĂÄĹĆÇČÉĘËĚÍÎĎĐŃŇÓÔŐÖ×ŘŮÚŰÜÝŢßŕáâăäĺćçčéęëěíîďđńňóôőö÷řůúűüýţ˙", 0 },
    { "ISO-8859-3", "csisolatin3 iso-ir-109 iso8859-3 iso88593 iso_8859-3 iso_8859-3:1988 l3 latin3",
      "\u00a0Ħ˘£¤\ufffdĤ§¨İŞĞĴ\u00ad\ufffdŻ°ħ²³´µĥ·¸ışğĵ½\ufffdżÀÁÂ\ufffdÄĊĈÇÈÉÊËÌÍÎÏ\ufffdÑÒÓÔĠÖ×ĜÙÚÛÜŬŜßàáâ\ufffdäċĉçèéêëìíîï\ufffdñòóôġö÷ĝùúûüŭŝ˙", 0 },
    { "ISO-8859-4", "csisolatin4 iso-ir-110 iso8859-4 iso88594 iso_8859-4 iso_8859-4:1988 l4 latin4",
      "\u00a0ĄĸŖ¤ĨĻ§¨ŠĒĢŦ\u00adŽ¯°ą˛ŗ´ĩļˇ¸šēģŧŊžŋĀÁÂÃÄÅÆĮČÉĘËĖÍÎĪĐŅŌĶÔÕÖ×ØŲÚÛÜŨŪßāáâãäåæįčéęëėíîīđņōķôõö÷øųúûüũū˙", 0 },
    { "ISO-8859-5", "csisolatincyrillic cyrillic iso-ir-144 iso8859-5 iso88595 iso_8859-5 iso_8859-5:1988",
      "\u00a0ЁЂЃЄЅІЇЈЉЊЋЌ\u00adЎЏАБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдежзийклмнопрстуфхцчшщъыьэюя№ёђѓєѕіїјљњћќ§ўџ", 0 },
    { "ISO-8859-6", "arabic asmo-708 csiso88596e csiso88596i csisolatinarabic ecma-114 iso-8859-6-e iso-8859-6-i iso-ir-127 iso8859-6 iso88596 iso_8859-6 iso_8859-6:1987",
      "\u00a0\ufffd\ufffd\ufffd¤\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\u060c\u00ad\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd"
      "\ufffd\ufffd\u061b\ufffd\ufffd\ufffd\u061f\ufffd\u0621\u0622\u0623\u0624\u0625\u0626\u0627\u0628\u0629\u062a\u062b\u062c\u062d\u062e\u062f\u0630\u0631"
      "\u0632\u0633\u0634\u0635\u0636\u0637\u0638\u0639\u063a\ufffd\ufffd\ufffd\ufffd\ufffd\u0640\u0641\u0642\u0643\u0644\u0645\u0646\u0647\u0648\u0649\u064a"
      "\u064b\u064c\u064d\u064e\u064f\u0650\u0651\u0652\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd", 0 },
    { "ISO-8859-7", "csisolatingreek ecma-118 elot_928 greek greek8 iso-ir-126 iso8859-7 iso88597 iso_8859-7 iso_8859-7:1987 sun_eu_greek",
      "\u00a0‘’£€₯¦§¨©ͺ«¬\u00ad\ufffd―°±²³΄΅Ά·ΈΉΊ»Ό½ΎΏΐΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡ\ufffdΣΤΥΦΧΨΩΪΫάέήίΰαβγδεζηθικλμνξοπρςστυφχψωϊϋόύώ\ufffd", 0 },
    { "ISO-8859-8", "csiso88598e csisolatinhebrew hebrew iso-8859-8-e iso-ir-138 iso8859-8 iso88598 iso_8859-8 iso_8859-8:1988 visual",
      "\u00a0\ufffd¢£¤¥¦§¨©×«¬\u00ad®¯°±²³´µ¶·¸¹÷»¼½¾\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd"
      "\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd‗\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8"
      "\u05d9\u05da\u05db\u05dc\u05dd\u05de\u05df\u05e0\u05e1\u05e2\u05e3\u05e4\u05e5\u05e6\u05e7\u05e8\u05e9\u05ea\ufffd\ufffd\u200e\u200f\ufffd", 0 },
    { "ISO-8859-8-I", "csiso88598i logical",
      "\u00a0\ufffd¢£¤¥¦§¨©×«¬\u00ad®¯°±²³´µ¶·¸¹÷»¼½¾\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd"
      "\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd‗\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8"
      "\u05d9\u05da\u05db\u05dc\u05dd\u05de\u05df\u05e0\u05e1\u05e2\u05e3\u05e4\u05e5\u05e6\u05e7\u05e8\u05e9\u05ea\ufffd\ufffd\u200e\u200f\ufffd", 0 },
    { "ISO-8859-10", "csisolatin6 iso-ir-157 iso8859-10 iso885910 l6 latin6",
      "\u00a0ĄĒĢĪĨĶ§ĻĐŠŦŽ\u00adŪŊ°ąēģīĩķ·ļđšŧž―ūŋĀÁÂÃÄÅÆĮČÉĘËĖÍÎÏÐŅŌÓÔÕÖŨØŲÚÛÜÝÞßāáâãäåæįčéęëėíîïðņōóôõöũøųúûüýþĸ", 0 },
    { "ISO-8859-13", "iso8859-13 iso885913",
      "\u00a0”¢£¤„¦§Ø©Ŗ«¬\u00ad®Æ°±²³“µ¶·ø¹ŗ»¼½¾æĄĮĀĆÄÅĘĒČÉŹĖĢĶĪĻŠŃŅÓŌÕÖ×ŲŁŚŪÜŻŽßąįāćäåęēčéźėģķīļšńņóōõö÷ųłśūüżž’", 0 },
    { "ISO-8859-14", "iso8859-14 iso885914",
      "\u00a0Ḃḃ£ĊċḊ§Ẁ©ẂḋỲ\u00ad®ŸḞḟĠġṀṁ¶ṖẁṗẃṠỳẄẅṡÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏŴÑÒÓÔÕÖṪØÙÚÛÜÝŶßàáâãäåæçèéêëìíîïŵñòóôõöṫøùúûüýŷÿ", 0 },
    { "ISO-8859-15", "csisolatin9 iso8859-15 iso885915 iso_8859-15 l9",
      "\u00a0¡¢£€¥Š§š©ª«¬\u00ad®¯°±²³Žµ¶·ž¹º»ŒœŸ¿ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞßàáâãäåæçèéêëìíîïðñòóôõö÷øùúûüýþÿ", 0 },
    { "ISO-8859-16", "",
      "\u00a0ĄąŁ€„Š§š©Ș«Ź\u00adźŻ°±ČłŽ”¶·žčș»ŒœŸżÀÁÂĂÄĆÆÇÈÉÊËÌÍÎÏĐŃÒÓÔŐÖŚŰÙÚÛÜĘȚßàáâăäćæçèéêëìíîïđńòóôőöśűùúûüęțÿ", 0 },
    { "KOI8-R", "cskoi8r koi koi8 koi8_r",
      "─│┌┐└┘├┤┬┴┼▀▄█▌▐░▒▓⌠■∙√≈≤≥\u00a0⌡°²·÷═║╒ё╓╔╕╖╗╘╙╚╛╜╝╞╟╠╡Ё╢╣╤╥╦╧╨╩╪╫╬©юабцдефгхийклмнопярстужвьызшэщчъЮАБЦДЕФГХИЙКЛМНОПЯРСТУЖВЬЫЗШЭЩЧЪ", 0 },
    { "KOI8-U", "koi8-ru",
      "─│┌┐└┘├┤┬┴┼▀▄█▌▐░▒▓⌠■∙√≈≤≥\u00a0⌡°²·÷═║╒ёє╔ії╗╘╙╚╛ґў╞╟╠╡ЁЄ╣ІЇ╦╧╨╩╪ҐЎ©юабцдефгхийклмнопярстужвьызшэщчъЮАБЦДЕФГХИЙКЛМНОПЯРСТУЖВЬЫЗШЭЩЧЪ", 0 },
    { "macintosh", "csmacintosh mac x-mac-roman",
      "ÄÅÇÉÑÖÜáàâäãåçéèêëíìîïñóòôöõúùûü†°¢£§•¶ß®©™´¨≠ÆØ∞±≤≥¥µ∂∑∏π∫ªºΩæø¿¡¬√ƒ≈∆«»…\u00a0ÀÃÕŒœ–—“”‘’÷◊ÿŸ⁄€‹›ﬁﬂ‡·‚„‰ÂÊÁËÈÍÎÏÌÓÔÒÚÛÙıˆ˜¯˘˙˚¸˝˛ˇ", 0 },
    { "windows-874", "dos-874 iso-8859-11 iso8859-11 iso885911 tis-620",
      "€\302\201\302\202\302\203\302\204…\302\206\302\207\302\210\302\211\302\212\302\213\302\214\302\215\302\216\302\217\302\220‘’“”•–—\302\230\302\231"
      "\302\232\302\233\302\234\302\235\302\236\302\237\u00a0กขฃคฅฆงจฉชซฌญฎฏฐฑฒณดตถทธนบปผฝพฟภมยรฤลฦวศษสหฬอฮฯะ\u0e31าำ\u0e34\u0e35\u0e36\u0e37\u0e38\u0e39"
      "\u0e3a\ufffd\ufffd\ufffd\ufffd฿เแโใไๅๆ\u0e47\u0e48\u0e49\u0e4a\u0e4b\u0e4c\u0e4d\u0e4e๏๐๑๒๓๔๕๖๗๘๙๚๛\ufffd\ufffd\ufffd\ufffd", 0 },
    { "windows-1250", "cp1250 x-cp1250",
      "€\302\201‚\302\203„…†‡\302\210‰Š‹ŚŤŽŹ\302\220‘’“”•–—\302\230™š›śťžź\u00a0ˇ˘Ł¤Ą¦§¨©Ş«¬\u00ad®Ż°±˛ł´µ¶·¸ąş»Ľ˝ľżŔÁÂĂÄĹĆÇČÉĘËĚÍÎĎĐŃŇÓÔŐÖ×ŘŮÚŰÜÝŢßŕáâăäĺćçč"
      "éęëěíîďđńňóôőö÷řůúűüýţ˙", 0 },
    { "windows-1251", "cp1251 x-cp1251",
      "ЂЃ‚ѓ„…†‡€‰Љ‹ЊЌЋЏђ‘’“”•–—\302\230™љ›њќћџ\u00a0ЎўЈ¤Ґ¦§Ё©Є«¬\u00ad®Ї°±Ііґµ¶·ё№є»јЅѕїАБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдежзийклмнопрстуфхцчшщъыьэюя", 0 },
    { "windows-1253", "cp1253 x-cp1253",
      "€\302\201‚ƒ„…†‡\302\210‰\302\212‹\302\214\302\215\302\216\302\217\302\220‘’“”•–—\302\230™\302\232›\302\234\302\235\302\236\302\237\u00a0΅Ά£¤¥¦§¨©"
      "\ufffd«¬\u00ad®―°±²³΄µ¶·ΈΉΊ»Ό½ΎΏΐΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡ\ufffdΣΤΥΦΧΨΩΪΫάέήίΰαβγδεζηθικλμνξοπρςστυφχψωϊϋόύώ\ufffd", 0 },
    { "windows-1254", "cp1254 csisolatin5 iso-8859-9 iso-ir-148 iso8859-9 iso88599 iso_8859-9 iso_8859-9:1989 l5 latin5 x-cp1254",
      "€\302\201‚ƒ„…†‡ˆ‰Š‹Œ\302\215\302\216\302\217\302\220‘’“”•–—˜™š›œ\302\235\302\236Ÿ\u00a0¡¢£¤¥¦§¨©ª«¬\u00ad®¯°±²³´µ¶·¸¹º»¼½¾¿ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏĞÑÒÓÔÕÖ×ØÙÚ"
      "ÛÜİŞßàáâãäåæçèéêëìíîïğñòóôõö÷øùúûüışÿ", 0 },
    { "windows-1255", "cp1255 x-cp1255",
      "€\302\201‚ƒ„…†‡ˆ‰\302\212‹\302\214\302\215\302\216\302\217\302\220‘’“”•–—˜™\302\232›\302\234\302\235\302\236\302\237\u00a0¡¢£\u20aa¥¦§¨©×«¬\u00ad®¯°±²"
      "³´µ¶·¸¹÷»¼½¾¿\u05b0\u05b1\u05b2\u05b3\u05b4\u05b5\u05b6\u05b7\u05b8\u05b9\u05ba\u05bb\u05bc\u05bd\u05be\u05bf\u05c0\u05c1\u05c2\u05c3\u05f0\u05f1"
      "\u05f2\u05f3\u05f4\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\ufffd\u05d0\u05d1\u05d2\u05d3\u05d4\u05d5\u05d6\u05d7\u05d8\u05d9\u05da\u05db\u05dc\u05dd\u05de"
      "\u05df\u05e0\u05e1\u05e2\u05e3\u05e4\u05e5\u05e6\u05e7\u05e8\u05e9\u05ea\ufffd\ufffd\u200e\u200f\ufffd", 0 },
    { "windows-1256", "cp1256 x-cp1256",
      "€\u067e‚ƒ„…†‡ˆ‰\u0679‹Œ\u0686\u0698\u0688\u06af‘’“”•–—\u06a9™\u0691›œ\u200c\u200d\u06ba\u00a0\u060c¢£¤¥¦§¨©\u06be«¬\u00ad®¯°±²³´µ¶·¸¹\u061b»¼½¾\u061f"
      "\u06c1\u0621\u0622\u0623\u0624\u0625\u0626\u0627\u0628\u0629\u062a\u062b\u062c\u062d\u062e\u062f\u0630\u0631\u0632\u0633\u0634\u0635\u0636×\u0637"
      "\u0638\u0639\u063a\u0640\u0641\u0642\u0643à\u0644â\u0645\u0646\u0647\u0648çèéêë\u0649\u064aîï\u064b\u064c\u064d\u064eô\u064f\u0650÷\u0651ù\u0652ûü"
      "\u200e\u200f\u06d2", 0 },
    { "windows-1257", "cp1257 x-cp1257",
      "€\302\201‚\302\203„…†‡\302\210‰\302\212‹\302\214¨ˇ¸\302\220‘’“”•–—\302\230™\302\232›\302\234¯˛\302\237\u00a0\ufffd¢£¤\ufffd¦§Ø©Ŗ«¬\u00ad®Æ°±²³´µ¶·ø¹ŗ»"
      "¼½¾æĄĮĀĆÄÅĘĒČÉŹĖĢĶĪĻŠŃŅÓŌÕÖ×ŲŁŚŪÜŻŽßąįāćäåęēčéźėģķīļšńņóōõö÷ųłśūüżž˙", 0 },
    { "windows-1258", "cp1258 x-cp1258",
      "€\302\201‚ƒ„…†‡ˆ‰\302\212‹Œ\302\215\302\216\302\217\302\220‘’“”•–—˜™\302\232›œ\302\235\302\236Ÿ\u00a0¡¢£¤¥¦§¨©ª«¬\u00ad®¯°±²³´µ¶·¸¹º»¼½¾¿ÀÁÂĂÄÅÆÇÈÉÊË"
      "\u0300ÍÎÏĐÑ\u0309ÓÔƠÖ×ØÙÚÛÜƯ\u0303ßàáâăäåæçèéêë\u0301íîïđñ\u0323óôơö÷øùúûüư\u20abÿ", 0 },
    { "x-mac-cyrillic", "x-mac-ukrainian",
      "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ†°Ґ£§•¶І®©™Ђђ≠Ѓѓ∞±≤≥іµґЈЄєЇїЉљЊњјЅ¬√ƒ≈∆«»…\u00a0ЋћЌќѕ–—“”‘’÷„ЎўЏџ№Ёёяабвгдежзийклмнопрстуфхцчшщъыьэю€", 0 },
    { "GBK", "chinese csgb2312 csiso58gb231280 gb2312 gb_2312 gb_2312-80 iso-ir-58 x-gbk", NULL, 1 },
    { "gb18030", "", NULL, 1 },
    { "Big5", "big5-hkscs cn-big5 csbig5 x-x-big5", NULL, 1 },
    { "EUC-JP", "cseucpkdfmtjapanese x-euc-jp", NULL, 1 },
    { "ISO-2022-JP", "csiso2022jp", NULL, 1 },
    { "Shift_JIS", "csshiftjis ms932 ms_kanji shift-jis sjis windows-31j x-sjis", NULL, 1 },
    { "EUC-KR", "cseuckr csksc56011987 iso-ir-149 korean ks_c_5601-1987 ks_c_5601-1989 ksc5601 ksc_5601 windows-949", NULL, 1 },
};
enum { COUNT = sizeof encodings / sizeof *encodings, UNKNOWN = 0xfffd };

const char *encoding_name(int encoding) { return encodings[encoding].name; }

int encoding_named(const char *name, size_t length) {
    for (; length && is_blank(*name); length--)
        name++;
    while (length && is_blank(name[length - 1]))
        length--;
    for (int i = 0; length && i < COUNT; i++) {
        if (strlen(encodings[i].name) == length && !strncasecmp(encodings[i].name, name, length))
            return i;
        for (const char *at = encodings[i].others; *at; at += strcspn(at, " "), at += *at == ' ')
            if (strcspn(at, " ") == length && !strncasecmp(at, name, length))
                return i;
    }
    return -1;
}

// Finds it in something like "text/html; charset=utf-8", or in the line of a header.
static int encoding_in_type(const char *type, size_t length) {
    const char *at = type, *end = at + length;
    for (;; at++) {
        while (end - at > 7 && strncasecmp(at, "charset", 7))
            at++;
        if (end - at <= 7)
            return -1;
        for (at += 7; at < end && is_blank(*at); at++)
            ;
        if (at < end && *at == '=')
            break;
    }
    for (at++; at < end && is_blank(*at); at++)
        ;
    const char quote = at < end && (*at == '"' || *at == '\'') ? *at++ : 0;
    size_t size = 0;
    while (at + size < end && (quote ? at[size] != quote : !is_blank(at[size]) && at[size] != ';'))
        size++;
    return encoding_named(at, size);
}

struct value { const char *at; size_t length; };
static int is_text(struct value v, const char *text) { return v.length == strlen(text) && !strncasecmp(v.at, text, v.length); }

// Reads the next attribute of a tag, and returns where it goes on, or NULL if there's none.
static const char *read_attribute(const char *at, const char *end, struct value *name, struct value *value) {
    while (at < end && (is_blank(*at) || *at == '/'))
        at++;
    if (at == end || *at == '>')
        return NULL;
    for (*name = (struct value){ at, 0 }; at < end && !is_blank(*at) && *at != '/' && *at != '>' && (*at != '=' || !name->length); at++)
        name->length++;
    *value = (struct value){ at, 0 };
    const char *next = at;
    while (next < end && is_blank(*next))
        next++;
    if (next == end || *next != '=')
        return at;
    for (at = next + 1; at < end && is_blank(*at); at++)
        ;
    const char quote = at < end && (*at == '"' || *at == '\'') ? *at++ : 0;
    for (*value = (struct value){ at, 0 }; at < end && (quote ? *at != quote : !is_blank(*at) && *at != '>'); at++)
        value->length++;
    return at + (quote && at < end);
}

// What a page says about itself, in a <meta> at its start.
static int encoding_in_page(const char *text, size_t size) {
    const char *at = text, *end = text + size;
    while (at < end && (at = memchr(at, '<', end - at))) {
        if (end - at > 3 && !memcmp(at, "<!--", 4)) {
            const char *close = memmem(at + 2, end - at - 2, "-->", 3);
            if (!close)
                return -1;
            at = close + 3;
            continue;
        }
        const int is_end = end - at > 1 && at[1] == '/';
        struct value tag = { at + 1 + is_end, 0 }, name, value, charset = { 0 }, content = { 0 }, kind = { 0 };
        for (at = tag.at; at < end && (is_letter(*at) || is_digit(*at)); at++)
            tag.length++;
        if (!tag.length)
            continue;
        static const char *const in_head[] = { "html", "head", "meta", "title", "link", "script", "style", "base", "noscript", "object", "template" };
        size_t i = 0;
        while (i < sizeof in_head / sizeof *in_head && !is_text(tag, in_head[i]))
            i++;
        if (at - text > 1024 && i == sizeof in_head / sizeof *in_head)
            return -1;               // here starts what people see, so nothing comes any more
        for (const char *next; (next = read_attribute(at, end, &name, &value)); at = next)
            *(is_text(name, "charset") ? &charset : is_text(name, "content") ? &content : is_text(name, "http-equiv") ? &kind : &name) = value;
        const int found = !is_text(tag, "meta") || is_end ? -1 : charset.at ? encoding_named(charset.at, charset.length)
                          : is_text(kind, "content-type") ? encoding_in_type(content.at, content.length) : -1;
        if (found >= 0)              // someone could read this, so it can't be one of those
            return found == UTF16 || found == UTF16_BIG ? UTF8 : found == OWN_SIGNS ? WINDOWS : found;
    }
    return -1;
}

// Reads the next letter of a UTF-8 text. Whatever makes no sense is one that's unknown, and as long as browsers say.
int is_whole_letter(const uint8_t *at, size_t left, size_t *length) {
    const uint8_t c = *at;
    const int more = c < 0x80 ? 0 : c >= 0xc2 && c <= 0xdf ? 1 : (c & 0xf0) == 0xe0 ? 2 : c >= 0xf0 && c <= 0xf4 ? 3 : -1;
    *length = 1;
    if (more < 0)
        return 0;
    for (int i = 1; i <= more; i++, ++*length) {
        const uint8_t least = i > 1 ? 0x80 : c == 0xe0 ? 0xa0 : c == 0xf0 ? 0x90 : 0x80, most = i > 1 ? 0xbf : c == 0xed ? 0x9f : c == 0xf4 ? 0x8f : 0xbf;
        if (i >= (int)left || at[i] < least || at[i] > most)
            return i >= (int)left ? -1 : 0;  // -1: it could go on in the next bytes
    }
    return 1;
}

static int is_utf8(const uint8_t *data, size_t size) {  // most texts are
    for (size_t i = 0, length; i < size; i += length)
        if (is_whole_letter(data + i, size - i, &length) <= 0)
            return 0;
    return 1;
}

static size_t mark_of(const uint8_t *data, size_t size, int *encoding) {  // the first bytes can be a sign for how the rest is written
    static const char *const marks[] = { [UTF8] = "\xef\xbb\xbf", [UTF16] = "\xff\xfe", [UTF16_BIG] = "\xfe\xff" };
    for (int i = UTF8; i <= UTF16_BIG; i++)
        if (size >= strlen(marks[i]) && !memcmp(data, marks[i], strlen(marks[i]))) {
            *encoding = i;
            return strlen(marks[i]);
        }
    return 0;
}

int encoding_of(const uint8_t *data, size_t size, const char *type, int is_page, int usual) {
    int found = -1;
    if (mark_of(data, size, &found))
        return found;
    found = encoding_in_type(type, strcspn(type, "\r\n"));
    if (found < 0 && is_page)
        found = encoding_in_page((const char *)data, size);
    if (found < 0 && size > 12 && !memcmp(data, "@charset \"", 10))
        found = encoding_named((const char *)data + 10, strcspn((const char *)data + 10, "\"\n"));
    return found >= 0 ? found : is_utf8(data, size) ? UTF8 : usual >= 0 ? usual : WINDOWS;
}

static void letters_of(int encoding, uint32_t letters[128]) {
    const char *text = encodings[encoding].letters;
    int count = 0;
    for (const char *at = text, *end = text ? text + strlen(text) : NULL; at < end; count++)
        letters[count] = read_utf8(&at, end);
    if (count == 96)
        memmove(letters + 32, letters, 96 * sizeof *letters);
    for (int i = 0; i < 128; i++)
        letters[i] = !text ? (uint32_t)(encoding == OWN_SIGNS ? 0xf780 + i : UNKNOWN) : count == 96 && i < 32 ? (uint32_t)(0x80 + i) : letters[i];
}

static uint32_t unit_at(const uint8_t *data, size_t size, size_t at, int is_big) {  // of UTF-16
    return at + 1 < size ? (uint32_t)data[at + !is_big] << 8 | data[at + is_big] : 0;
}

char *text_read(const uint8_t *data, size_t size, int encoding, size_t *length) {
    int marked = encoding;
    const size_t skip = mark_of(data, size, &marked);
    if (marked == encoding)
        data += skip, size -= skip;
    const int is_clean = encoding == UTF8 && is_utf8(data, size), is_two = encoding == UTF16 || encoding == UTF16_BIG;
    char *text = malloc(is_clean ? size + 1 : size * 3 + 4), *to = text;
    if (!text)
        return NULL;
    uint32_t letters[128];
    if (is_clean && size)
        to = memcpy(text, data, size), to += size;
    else if (encoding != UTF8 && !is_two)
        letters_of(encoding, letters);
    for (size_t i = 0, count = 1; !is_clean && i < size; i += count, count = 1) {
        if (is_two) {
            const uint32_t a = unit_at(data, size, i, encoding == UTF16_BIG), b = unit_at(data, size, i + 2, encoding == UTF16_BIG);
            const int is_pair = a >= 0xd800 && a < 0xdc00 && b >= 0xdc00 && b < 0xe000;
            count = is_pair ? 4 : 2;
            to += write_utf8(to, is_pair ? 0x10000 + ((a - 0xd800) << 10) + b - 0xdc00 : (a >= 0xd800 && a < 0xe000) || i + 1 == size ? UNKNOWN : a);
        } else if (data[i] < 0x80) {
            *to++ = data[i];
        } else if (encoding == UTF8) {
            const int is_good = is_whole_letter(data + i, size - i, &count) > 0;
            memcpy(to, is_good ? (const char *)data + i : "\xef\xbf\xbd", is_good ? count : 3);
            to += is_good ? count : 3;
        } else {
            count = 1 + (encodings[encoding].is_wide && i + 1 < size && data[i + 1] >= 0x40);
            to += write_utf8(to, letters[data[i] - 0x80]);
        }
    }
    *to = 0;
    *length = to - text;
    return text;
}

int encoding_byte(int encoding, uint32_t letter) {
    uint32_t letters[128];
    if (letter < 0x80 || encoding == UTF8)
        return letter < 0x80 ? (int)letter : -1;
    letters_of(encoding, letters);
    for (int i = 0; letter != UNKNOWN && i < 128; i++)
        if (letters[i] == letter)
            return 0x80 + i;
    return -1;
}
