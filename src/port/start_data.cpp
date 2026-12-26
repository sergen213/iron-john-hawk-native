// What the program's data holds before the first function runs. All other data begins as 0.
#include "port/start_data.h"
#include <array>
#include <cstring>
#include <iterator>
#include <sys/mman.h>
#include "core/log.h"
#include "port/port.h"

namespace ijh::port {
using namespace guest;
namespace {
constexpr addr kData = 0x441000, kDataEnd = 0x514000;

// ---- the languages of the game's text files --------------------------------------------------------------------------------------------------------------
constexpr const char* kObjectKeywords[] = {          // of types and objects
    "ENDHANDLE", "PERSISTENT", "SCRIPT", "EVENTLOCAL", "EVENTGLOBAL", "XCONTROL", "YCONTROL", "SHADOWX", "SHADOWY", "ACTION", "RACTION", "SACTION",
    "ENDACTION", "DBRANCH", "BRANCH", "INIT", "HANDLE", "ENDOBJECT", "X", "Y", "Z", "DIR", "FRAME", "DESTACTION", "PBMAGNET", "RED", "GREEN", "BLUE",
};
constexpr const char* kLevelKeywords[] = {           // of descriptions of levels
    "ID", "LOADSCREEN", "SIZE", "GRAVITY", "STEPUP", "TILES", "ENDTILES", "AREAMASK", "AREAMASKOFS", "MAP", "TILEW", "TILEH", "WIDTH", "HEIGHT",
    "ENDMAP", "BACKDROP", "HOR", "VER", "ENDBACKDROP", "HANDLE", "OBJECT", "ENDOBJECT", "SCRIPT", "CDTRACK", "RED", "GREEN", "BLUE", "POINTLIGHT",
};
struct Operation { const char* name; uint16_t least, most; };    // of scripts, with the number of parameters. No text can name those that begin with a space.
constexpr Operation kOperations[] = {
    {" IF", 4, 4}, {" IGOTO", 1, 1}, {" GOTO", 1, 1}, {"EXIT", 0, 0}, {"ERROR", 1, 11}, {"WARNING", 1, 11}, {"DEBUGOUT", 1, 11},
    {"DEBUGBREAK", 1, 1}, {"INC", 1, 1}, {"DEC", 1, 1}, {"MOVE", 2, 2}, {"ADD", 2, 2}, {"SUB", 2, 2}, {"MUL", 2, 2}, {"DIV", 2, 2}, {"AND", 2, 2},
    {"OR", 2, 2}, {"XOR", 2, 2}, {"SHL", 2, 2}, {"SHR", 2, 2}, {"SWAP", 2, 2}, {"ABS", 1, 1}, {"RAND", 2, 2}, {"MOD", 2, 2}, {"LOCALPROC", 1, 11},
    {"GLOBALPROC", 1, 11}, {"EVENT", 1, 11}, {"TGTEVENT", 1, 11}, {"OBJEVENT", 2, 12}, {"ISOBJECTINAREA", 3, 3}, {"TGTDIST", 1, 1},
    {"OBJDIST", 2, 2}, {"LINEDIST", 5, 5}, {"TGTDIR", 1, 1}, {"OBJDIR", 2, 2}, {"LINEDIR", 5, 5}, {"TGTANGLE", 1, 1}, {"OBJANGLE", 2, 2},
    {"LINEANGLE", 5, 5}, {"ANGLEDISTTOPOINT", 4, 4}, {"FLATANGLEDISTTOPOINT", 4, 4}, {"TGTIDX", 1, 1}, {"TGTPOS", 3, 3}, {"SETTGT", 2, 6},
    {"EVENTAREA", 2, 12}, {"TGTEVENTAREA", 2, 12}, {"GETVEL", 2, 2}, {"SETVEL", 2, 2}, {"ADDVEL", 2, 2}, {"FLATSETVEL", 2, 2}, {"FLATADDVEL", 2, 2},
    {"GETTGTVEL", 2, 2}, {"SETTGTVEL", 2, 2}, {"FLATSETTGTVEL", 2, 2}, {"ADDTGTVEL", 2, 2}, {"FLATADDTGTVEL", 2, 2}, {"CLAMPSPEED", 1, 1},
    {"CLAMPSPEEDRELTOVEL", 3, 3}, {"COPYOBJECTVEL", 2, 2}, {"ADDOBJECTVEL", 2, 2}, {"SETFOCUS", 1, 1}, {"ADDFOCUS", 1, 1}, {"DELFOCUS", 1, 1},
    {"UPDATESCREENPOS", 0, 0}, {"SETTGTLVAR", 2, 2}, {"GETTGTLVAR", 2, 2}, {"MOVEADDR", 2, 2}, {"SETGVAR", 2, 2}, {"GETGVAR", 2, 2},
    {"SETTILE", 4, 4}, {"CREATEOBJ", 3, 3}, {"REMOVEOBJ", 1, 1}, {"GETFIRSTOBJ", 2, 2}, {"GETLASTOBJ", 2, 2}, {"GETNEXTOBJ", 3, 3},
    {"GETPREVOBJ", 3, 3}, {"LINEOFSIGHT", 3, 3}, {"LINEOFSIGHTXYZ", 5, 5}, {"LOCKSCREEN", 0, 0}, {"UNLOCKSCREEN", 0, 0}, {"LOADBMP", 3, 13},
    {"RELEASEBMP", 1, 1}, {"DRAWBMP", 3, 3}, {"FONTHEIGHT", 2, 2}, {"STRINGWIDTH", 2, 12}, {"STRINGWIDTHF", 3, 13}, {"DRAWSTRING", 3, 13},
    {"EASYSTRING", 2, 12}, {"DRAWSTRINGF", 4, 14}, {"CENTERSTRINGF", 4, 14}, {"DRAWLINE", 5, 5}, {"DRAWBOX", 5, 5}, {"FLIP", 0, 0},
    {"DRAWTOSCREEN", 0, 0}, {"CREATEOFFSCREENBUFFER", 2, 4}, {"CREATEVISIBLEPAGECOPY", 2, 2}, {"DESTROYOFFSCREENBUFFER", 1, 1},
    {"DRAWTOBUFFER", 1, 1}, {"DRAWBUFFERSCALED", 5, 5}, {"PUSHDRAWCFG", 0, 0}, {"POPDRAWCFG", 0, 0}, {"DRAWBOSSBAR", 1, 1}, {"LOADSOUND", 3, 13},
    {"LOADVOICE", 3, 13}, {"RELEASESOUND", 1, 1}, {"PLAYSOUND", 1, 1}, {"PLAYSOUNDLOOP", 2, 2}, {"SETSOUNDPOS", 4, 4}, {"SETSOUNDVOLUME", 2, 2},
    {"GETSOUNDVOLUME", 2, 2}, {"ISSOUNDCLOSER", 5, 5}, {"STOPSOUND", 1, 1}, {"GETSOUNDSTATUS", 2, 2}, {"PAUSEALLSOUNDS", 0, 0},
    {"RESUMEALLSOUNDS", 0, 0}, {"SETCDTRACK", 1, 1}, {"GETCDTRACK", 1, 1}, {"CREATEAREAABS", 8, 24}, {"CREATEAREAREL", 8, 24},
    {"CREATEAREACOPY", 3, 3}, {"REMOVEAREA", 1, 1}, {"COPYAREA", 2, 2}, {"ENABLEAREA", 2, 2}, {"MOVEAREA", 4, 4}, {"ROTATEAREA", 4, 4},
    {"GETAREATOP", 2, 2}, {"GETAREABOT", 2, 2}, {"GETAREAATPOINT", 3, 3}, {"ISPOINTINAREA", 5, 5}, {"ISAREAENABLED", 2, 2}, {"AREAIDTOINDEX", 2, 2},
    {"GETAREAID", 2, 2}, {"GETFIRSTAREA", 2, 2}, {"GETLASTAREA", 2, 2}, {"GETNEXTAREA", 3, 3}, {"GETPREVAREA", 3, 3}, {"GETAMBIENTRGB", 3, 3},
    {"SETAMBIENTRGB", 3, 3}, {"CREATEPTLIGHT", 9, 9}, {"REMOVEPTLIGHT", 1, 1}, {"MOVEPTLIGHT", 4, 4}, {"GETPTLIGHTRGB", 4, 4},
    {"SETPTLIGHTRGB", 4, 4}, {"SETPTLIGHTRANGE", 2, 2}, {"CREATEAREALIGHT", 11, 27}, {"REMOVEAREALIGHT", 1, 1}, {"ENABLEAREALIGHT", 2, 2},
    {"MOVEAREALIGHT", 4, 4}, {"GETAREALIGHTRGB", 4, 4}, {"SETAREALIGHTRGB", 4, 4}, {"AREALIGHTIDTOINDEX", 2, 2}, {"GETAREALIGHTID", 2, 2},
    {"FINDPATHTOTGT", 1, 1}, {"FINDPATHTOOBJ", 2, 2}, {"FINDPATHTOPOS", 4, 4}, {"REMOVEPATH", 0, 0}, {"GETPATHPOINT", 4, 4}, {"DIRECTPATH", 4, 4},
    {"NEWLEVEL", 1, 11}, {"IOOPENFILE", 3, 3}, {"IOOPENBUFFER", 3, 3}, {"IOCLOSE", 1, 1}, {"IOREAD", 2, 2}, {"IOWRITE", 2, 2}, {"DELETEFILE", 1, 1},
    {"DELETEBUFFER", 1, 1}, {"PLAYMOVIE", 1, 1}, {"PLAYRATEDMOVIE", 2, 2}, {"SAVEDIALOG", 2, 2}, {"RESTOREDIALOG", 2, 2}, {"OPTIONSDIALOG", 0, 0},
    {"QUITGAME", 0, 0}, {"SETMASKAREA", 1, 1}, {"SETTGTMASKAREA", 1, 1}, {"SETSHADOW", 1, 1}, {"FXLINE1", 7, 7}, {"UPDATEKEYS", 0, 0},
    {"STEADYPANHANDLE", 8, 8}, {"FLASHPANHANDLE", 8, 8}, {"READINIINT", 3, 3}, {"WRITEINIINT", 3, 3}, {"CLEARLOADTIME", 0, 0},
    {"SHOWLOADTIME", 0, 0}, {"CLEARLOADSIZE", 0, 0}, {"SHOWLOADSIZE", 0, 0}, {"DUMPLOADDATA", 0, 0}, {"DUMPHEAP", 0, 0}, {"SHOWFRAMERATE", 0, 0},
    {"GETFRAMERATE", 1, 1}, {"SCREENSHOT", 0, 0}, {"STARTSHOWMOUSEPOINTER", 0, 0}, {"UPDATESHOWMOUSEPOINTER", 3, 3}, {"DRAWSHOWMOUSEPOINTER", 0, 0},
    {"STOPSHOWMOUSEPOINTER", 0, 0}, {"HIDEMOUSEPOINTER", 0, 0}, {"UNHIDEMOUSEPOINTER", 0, 0},
};

// ---- texts and numbers ---------------------------------------------------------------------------------------------------------------------------------------
struct Text { addr where; const char* text; };
constexpr Text kTexts[] = {
    {0x4447b8, "IronJohn.INI"}, {0x4448cc, "Options"}, {0x44c700, "Options"}, {0x44c6f8, "NoSound"},
    {0x449588, "prog.fnt"}, {0x4495b4, "comicw.yaf"}, {0x4495e4, "comicb.yaf"}, {0x44a9e4, "MISC\\POINT.TGA"}, {0x44c61c, "rb"},
    {0x44b634, "The game CD is required to play. Please insert it and try again."},
};
struct Number { addr where; uint32_t value; };
constexpr Number kNumbers[] = {
    {0x44477c, 1},                        // type of the picture that stands for one there is no memory for: plain,
    {0x444780, 10}, {0x444784, 10},       // 10 x 10
    {0x445ff8, 1},                        // dialogs show the pointer
    {0x446f00, ~0u},                      // no volume is in use yet
    {0x447080, 1},                        // the program is in front
};
constexpr addr kNoMode = 0x447078;        // a byte: number of the picture's size, none yet
constexpr addr kSizes = 0x4470b0;         // of the picture: name, width, height; only the first one is in use

addr copy(const char* text) { return text ? strdup(text) : 0; }
template <size_t N> void put_words(addr to, const char* const (&words)[N]) { for (size_t n = 0; n < N; ++n) ref<addr>(to + addr(n) * 4) = copy(words[n]); }

} // namespace

bool put_start_data() {
    if (mprotect(ptr(kData), kDataEnd - kData, PROT_READ | PROT_WRITE)) { log::error(log::Cat::Compat, "no memory for the game's data: {}", std::strerror(errno)); return false; }
    for (const Text& t : kTexts) std::strcpy(ptr<char>(t.where), t.text);
    for (const Number& n : kNumbers) ref<uint32_t>(n.where) = n.value;
    ref<int8_t>(kNoMode) = -1;
    struct Size { addr name; int32_t w, h; };
    ref<Size>(kSizes) = {copy("640x400x16"), 640, 400};
    put_words(0x446808, kObjectKeywords);
    put_words(0x446fb0, kLevelKeywords);
    struct Form { addr name; uint16_t least, most; };
    for (size_t n = 0; n < std::size(kOperations); ++n) ref<Form>(0x4468d0 + addr(n) * 8) = {copy(kOperations[n].name), kOperations[n].least, kOperations[n].most};
    return true;
}
} // namespace ijh::port
