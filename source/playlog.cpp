#include "playlog.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>

// nintendo only counts in focus AND signed in, so same here. popups dont stop their clock, only home, sleep n closing the game

static const i64 TWO_DAYS = 48 * 3600;

// some games r a few programs in a trenchcoat n the log writes whichever one is up. only the last 3 hex digits differ
static bool same(u64v a, u64v b) { return ((a ^ b) & ~(u64v)0xFFF) == 0; }

void PlayLog::begin(u64v a) {
    run = true;
    app = a;
    focus = capped = covered = false;
    users.clear();
}

void PlayLog::emit(const Who& w, const PlayClock& end) {
    const PlayClock& a = w.in.n > focusAt.n ? w.in.at : focusAt.at;
    // steady clock for the length, kasi the user one can jump mid game. over 48h in one go? only if both clocks swear it happened
    i64 len = end.steady - a.steady, other = end.user - a.user;
    if (len < 0 || (len > TWO_DAYS && std::llabs(len - other) > 600)) len = other > TWO_DAYS ? 0 : other;
    if (len <= 0) return;
    raw.push_back(Raw{{w.uid[0], w.uid[1]}, app, len, end});
}

void PlayLog::close(const PlayClock& end) {
    if (focus) for (auto& w : users) emit(w, capped ? cap : end);
    focus = capped = covered = false;
}

// crash, dead battery, hole in the log = no goodbye, so it ends at the last thing we saw. any longer n u get 14h of tetris
void PlayLog::lost() {
    if (!capped && last.steady - focusAt.at.steady > TWO_DAYS) focus = false;
    close(covered ? coverAt : last);
}

void PlayLog::add(const PlayEvent& e) {
    n++;
    switch (e.kind) {
        case PK_LAUNCH:
            lost();
            begin(e.app);
            break;
        case PK_FOCUS:
            if (!run || !same(app, e.app)) { lost(); begin(e.app); }
            if (capped) close(cap);
            if (!focus) { focus = true; focusAt.at = e.at; focusAt.n = n; }
            covered = false;
            break;
        case PK_COVER:
            if (!run || !same(app, e.app)) break;
            if (!thru) close(e.at);
            else if (focus && !covered) { covered = true; coverAt = e.at; }
            break;
        case PK_BLUR:
            if (run && same(app, e.app)) close(e.at);
            break;
        case PK_HOME:
            close(e.at);   // usually closed already. if the game crashed tho, this is the only goodbye we get
            break;
        case PK_ALIVE:
            break;
        case PK_EXIT:
            if (run && same(app, e.app)) { close(e.at); run = false; users.clear(); }
            break;
        // comes a few secs AFTER in focus. wag mo i-skip a focus w/ nobody signed in, or every launch loses its first stretch
        case PK_LOGIN:
            if (run) {
                bool have = false;
                for (auto& w : users) if (w.uid[0] == e.uid[0] && w.uid[1] == e.uid[1]) have = true;
                if (!have) { Who w; w.uid[0] = e.uid[0]; w.uid[1] = e.uid[1]; w.in.at = e.at; w.in.n = n; users.push_back(w); }
            }
            break;
        case PK_LOGOUT:
            for (size_t i = 0; i < users.size(); i++)
                if (users[i].uid[0] == e.uid[0] && users[i].uid[1] == e.uid[1]) {
                    if (focus) emit(users[i], capped ? cap : e.at);
                    users.erase(users.begin() + i);
                    break;
                }
            break;
        // for custom home menus, games there can sleep w/o ever losing focus. dreaming about zelda isnt playing zelda
        case PK_SLEEP:
        case PK_OFF:
            if (focus && !capped) { capped = true; capSleep = e.kind == PK_SLEEP; cap = e.at; }
            break;
        case PK_WAKE:
            if (focus && capped && capSleep) {
                bool back = !covered;
                close(cap);
                if (back) { focus = true; focusAt.at = e.at; focusAt.n = n; }
            }
            break;
        default:
            lost();
            run = false;
            users.clear();
            break;
    }
    if (e.kind != PK_HOLE) last = e.at;
}

// time travelers (hi animal crossing) break the user clock. nintendo's wins, but only if both agree today n steady backs it up
i64 PlayLog::realTime(const PlayClock& c) const {
    const i64 BIG = 6 * 3600;
    if (last.net < SWITCH_BDAY || c.net < SWITCH_BDAY || std::llabs(last.user - last.net) > 3600) return c.user;
    if (std::llabs(c.user - c.net) < BIG) return c.user;
    if (std::llabs((last.net - c.net) - (last.steady - c.steady)) > BIG) return c.user;
    return c.net;
}

std::vector<PlayStretch> PlayLog::finish() {
    // no close for a plain "still in focus" on purpose. thats us, reading the log rn
    if (capped) close(cap);
    else if (covered) close(coverAt);
    std::vector<PlayStretch> out;
    out.reserve(raw.size());
    for (auto& r : raw) {
        PlayStretch p;
        p.uid[0] = r.uid[0];
        p.uid[1] = r.uid[1];
        p.s.app = r.app;
        p.s.end = realTime(r.end);
        p.s.start = p.s.end - r.len;
        if (p.s.start >= SWITCH_BDAY) out.push_back(p);
    }
    *this = PlayLog(thru);
    return out;
}

// nobody says which "lost focus" is a popup n which is home, honestly we guessed from the order in the headers. so check: popups
// r short n our total cant beat the console's own. sus = dont count em, better than a night on the home menu counting as zelda
bool popupsCount(const std::vector<PlayStretch>& strict, const std::vector<PlayStretch>& thru, const std::vector<PlayTotal>& console) {
    typedef std::array<u64v, 3> Key;
    std::map<Key, std::pair<i64, i64>> sum;
    i64 a = 0, b = 0, over = 0;
    for (auto& p : strict) { i64 s = p.s.end - p.s.start; a += s; sum[Key{p.uid[0], p.uid[1], p.s.app}].first += s; }
    for (auto& p : thru) { i64 s = p.s.end - p.s.start; b += s; sum[Key{p.uid[0], p.uid[1], p.s.app}].second += s; }
    if (b - a > std::max<i64>(3600, a / 10)) return false;
    for (auto& c : console) {
        auto f = sum.find(Key{c.uid[0], c.uid[1], c.app});
        i64 most = c.secs % 60 ? c.secs : c.secs + 59;   // old firmwares only keep whole minutes. yung butal, bye
        if (f != sum.end()) over += std::max<i64>(0, f->second.second - std::max(f->second.first, most));
    }
    return over <= std::max<i64>(120, b / 200);
}
