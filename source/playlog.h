// give it the log oldest first. no switch stuff in here on purpose, so a pc can chew on real ones w/ the exact same code
#pragma once
#include "platform.h"

enum PlayKind { PK_LAUNCH, PK_EXIT, PK_FOCUS, PK_BLUR, PK_LOGIN, PK_LOGOUT, PK_SLEEP, PK_WAKE, PK_OFF, PK_BOOT,
                PK_HOLE,
                PK_HOME,
                PK_ALIVE,
                PK_COVER };  // keyboard, controller screen, user select on top of the game. home button n sleep r PK_BLUR

static const i64 SWITCH_BDAY = 1488326400;   // march 2017. any clock older than that is just lying

struct PlayClock {
    i64 user = 0;
    i64 net = 0;      // nintendo's own clock. 0 or pure nonsense if the console never went online
    i64 steady = 0;   // never stops, not even turned off. ang sipag
};
struct PlayEvent {
    int kind = PK_HOLE;
    u64v app = 0;
    u64v uid[2] = {0, 0};
    PlayClock at;
};
struct PlayStretch {
    u64v uid[2] = {0, 0};
    Session s;
};

class PlayLog {
  public:
    explicit PlayLog(bool thruPopups = false) : thru(thruPopups) {}
    void add(const PlayEvent& e);
    std::vector<PlayStretch> finish();

  private:
    struct Mark { PlayClock at; int n = 0; };                 // n = how many events in, so "which came later" never trusts a clock
    struct Who { u64v uid[2]; Mark in; };
    struct Raw { u64v uid[2]; u64v app; i64 len; PlayClock end; };

    void begin(u64v app);
    void close(const PlayClock& end);
    void lost();
    void emit(const Who& w, const PlayClock& end);
    i64 realTime(const PlayClock& c) const;

    bool thru;
    bool run = false, focus = false, capped = false, capSleep = false, covered = false;
    u64v app = 0;
    Mark focusAt;
    PlayClock cap, last, coverAt;
    std::vector<Who> users;
    std::vector<Raw> raw;
    int n = 0;
};

struct PlayTotal { u64v uid[2]; u64v app; i64 secs; };
bool popupsCount(const std::vector<PlayStretch>& strict, const std::vector<PlayStretch>& thru, const std::vector<PlayTotal>& console);
