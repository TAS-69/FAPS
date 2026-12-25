// Dragging on the Studio's timeline (core/timedrag.h): the seconds under the pointer, a block moved and trimmed within its
// limits, a drag put back where it began, what it is caught by, the fine tenth of the way, the steps and the text of a
// time, the view moving on at its edges, tempo from taps, a block's handles - blends, slip and stretch - and a group, still to
// come, tried on the same pieces.
#include "../core/timedrag.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace faps::timedrag;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++failures;
}
bool near(double a, double b, double within = 1e-4) { return std::fabs(a - b) <= within; }

const Unit seconds, frames{30}, sixty{60}, film{24};
const Catch nothing;

// A block dragged `gone` seconds with nothing about, in hundredths.
Times moved(const Times& from, const Rules& rules, Part part, double gone, const Catch& by = nothing, double steps = 100.) {
    return placed(from, rules, part, land(gone, holdOf(from, rules, part), by, steps).change);
}
}

int main() {
    // ---- Seconds and pixels ----
    {
        View view{100., 60., 2.};
        check(near(view.x(3.), 160.) && near(view.seconds(160.), 3.) && near(view.seconds(view.x(7.123)), 7.123, 1e-9), "a second and its pixel, there and back");
        // The wheel turned about the pointer, or the view moved on, while something is held: the second under the
        // pointer is what counts, so what is held stays under it.
        Travel travel;
        travel.begin(view.seconds(220.), 220.);
        travel.follow(view.seconds(280.), 280., false, 4.);
        const double before = travel.gone();
        const double under = view.seconds(280.);
        view.perSecond = 144.;
        view.scroll = under - (280. - view.left) / view.perSecond;
        travel.follow(view.seconds(280.), 280., false, 4.);
        check(near(before, 1.) && near(travel.gone(), before, 1e-9), "zoomed about the pointer in the middle of a drag, nothing moves");
        view.scroll += .5;
        travel.follow(view.seconds(280.), 280., false, 4.);
        check(near(travel.gone(), before + .5, 1e-9), "the view moved on under a pointer held still takes what is held along");
        // Pressed while the view is still on its way after a notch of the wheel, with a hand that shakes a little: a click.
        travel.begin(view.seconds(300.), 300.);
        for (int i = 0; i < 20; ++i) {
            view.scroll += .4;
            view.perSecond *= .97;
            travel.follow(view.seconds(300. + i % 3), 300. + i % 3, false, 4.);
        }
        check(!travel.moved() && travel.gone() == 0., "the view gliding on under a click is no drag");
        travel.follow(view.seconds(305.), 305., false, 4.);
        check(travel.moved(), "the pointer moving on is");
    }

    // ---- How far it has gone ----
    {
        const double pps = 60.;
        Travel t;
        t.begin(10., 0.);
        t.follow(10. + 3. / pps, 3., false, 4.);
        check(!t.moved() && t.gone() == 0., "a click that shakes three pixels moves nothing");
        t.follow(10. + 5. / pps, 5., false, 4.);
        check(t.moved() && near(t.gone(), 5. / pps, 1e-9), "past the slack, it is where the pointer is");
        t.follow(10., 0., false, 4.);
        check(t.moved() && std::fabs(t.gone()) < 1e-9, "and the pointer taken back takes it back");
        // The study's case: 100 px as the pointer goes, then 100 px with Alt held, at 60 px a second.
        t.begin(0., 0.);
        for (int i = 1; i <= 100; ++i) t.follow(i / pps, i, false, 4.);
        const double plain = t.gone();
        t.follow(100. / pps, 100., true, 4.);
        const double pressed = t.gone();
        for (int i = 101; i <= 200; ++i) t.follow(i / pps, i, true, 4.);
        const double fine = t.gone();
        t.follow(200. / pps, 200., false, 4.);
        check(near(plain, 1.6667) && near(fine - plain, .16667), "with Alt held a tenth of the way counts");
        check(pressed == plain && t.gone() == fine, "and it does not jump as Alt goes down or comes up");
        t.begin(5., 300., 1.25);
        check(t.moved() && t.gone() == 1.25, "pressed away from what it holds, the way there counts at once");
    }

    // ---- A block moved and trimmed ----
    {
        const Rules clip{true, true, 2.f}, face;
        const Times from{2.f, 4.f, 1.f};
        check(moved(from, clip, Part::whole, 1.) == Times{3.f, 4.f, 1.f}, "moved, its length and its place in its file stay");
        check(moved(from, clip, Part::whole, -9.) == Times{0.f, 4.f, 1.f}, "moved left past the start, it stops at 0");
        const auto trimmed = moved(from, clip, Part::start, .5);
        check(near(trimmed.start, 2.5) && near(trimmed.length, 3.5) && near(trimmed.in, 2.), "its start trimmed at speed 2: the end stays, and From goes on twice as far");
        const auto earliest = moved(from, clip, Part::start, -5.);
        check(near(earliest.start, 1.5) && near(earliest.in, 0.) && near(earliest.length, 4.5), "its start cannot pass the beginning of its file");
        check(near(moved(from, face, Part::start, -5.).start, 0.) && near(moved(from, face, Part::start, -5.).length, 6.), "a block without a file trims back to 0");
        {
            // One that begins far into the scene may last past the two hours a pack's times go to.
            const auto grown = moved({699.0069f, 6521.9873f, 0.f}, face, Part::start, -699.);
            check(grown.length <= 7200.0005f && near(grown.length, 7200., 1e-3) && near(double(grown.start) + grown.length, 699.0069 + 6521.9873, 2e-3), "nor does it grow longer than a pack takes, and its end stays");
        }
        const auto shortest = moved(from, face, Part::start, 50.);
        check(near(shortest.length, .05) && near(shortest.start, 5.95), "its start stops just short of its end");
        check(near(moved(from, face, Part::end, -50.).length, .05) && near(moved(from, face, Part::end, 3.).length, 7.), "and its end just short of its start, or as far as wanted");
        Rules sound{true, true};
        sound.least = leastSound;
        check(near(moved(from, sound, Part::end, -50.).length, .02), "a sound may be as short as its number allows");
        const Rules moment{false};
        check(moved({6.f, 0.f, 0.f}, moment, Part::whole, -7.).start == 0.f && near(moved({6.f, 0.f, 0.f}, moment, Part::whole, 1.234).start, 7.23), "an action moves, by hundredths");
        // A stage's join: between its own start and the next stage's end.
        Rules stage;
        stage.least = leastStage;
        stage.last = 16. - .1;
        const Times first{0.f, 8.f, 0.f};
        check(near(moved(first, stage, Part::end, 30.).length, 15.9) && near(moved(first, stage, Part::end, -30.).length, .1), "a join stops a tenth of a second short of the joins beside it");
        // Something already out of bounds is not pulled in by being touched.
        const Times odd{3.f, .02f, 0.f};
        check(moved(odd, face, Part::end, -1.) == odd && moved(odd, face, Part::start, 1.) == odd, "a block already shorter than its least stays as it is, trimmed further in");
        check(moved({7100.f, 10.f, 0.f}, face, Part::whole, 500.) == Times{7200.f, 10.f, 0.f} && near(moved({7100.f, 10.f, 0.f}, face, Part::end, 500.).length, 100., 1e-3),
              "a block begins no later than two hours in, and ends no later when trimmed");
    }

    // ---- Put back ----
    {
        // Times as imports leave them, on no step at all: a drag out and back gives every number back to the last bit,
        // whatever lies near and in whatever unit times show.
        const Times from{.83333f, 3.14159f, .27183f};
        const Rules rules{true, true, 1.37f};
        const std::vector<Target> near_{{.8, "a"}, {.86, "b"}, {4., "c"}, {3.95, "d"}};
        Catch by{true, &near_, nullptr, .13};
        bool back = true, away = true;
        for (const auto part : {Part::whole, Part::start, Part::end})
            for (const auto& unit : {seconds, frames, sixty, film})
                for (const double way : {-.5, .013, .7, 2.9}) {
                    Travel t;
                    t.begin(1., 60.);
                    const auto hold = holdOf(from, rules, part);
                    for (int i = 1; i <= 37; ++i) t.follow(1. + way * i / 37., 60. + way * i, false, 0.);
                    const auto out = placed(from, rules, part, land(t.gone(), hold, by, stepsPerSecond(unit, false, true)).change);
                    for (int i = 36; i >= 0; --i) t.follow(1. + way * i / 37., 60. + way * i, i % 2 == 0, 0.);
                    t.follow(1., 60., false, 0.);
                    // Fine half the way back, it is not back yet: the rest of the way goes one to one.
                    t.follow(1. - t.gone(), 60., false, 0.);
                    back = back && placed(from, rules, part, land(t.gone(), hold, by, stepsPerSecond(unit, false, true)).change) == from;
                    if (way > .5) away = away && out != from;
                }
        check(back, "a drag taken back to where it began leaves every number as it was");
        check(away, "having really gone somewhere meanwhile");
    }

    // ---- One drag, press to letting go ----
    {
        const std::vector<Target> targets{{8.3333, "Turning's end"}};
        const Catch by{true, &targets, nullptr, reachOf(8., 60.)};
        const Times from{5.f, 2.f, 0.f};
        const Rules face;
        const auto at = [&](double pixels, bool alt = false) { return Pointer{6. + pixels / 60., pixels, 4., alt}; };
        const auto start = [&](const Drag& d) { return placed(from, face, Part::whole, d.landed().change).start; };
        Drag d;
        d.begin(6., 0., holdOf(from, face, Part::whole));
        d.follow(at(3), seconds, by);
        check(!d.moved() && start(d) == 5.f, "a drag: nothing moves on a click");
        d.follow(at(61), seconds, by);
        check(d.moved() && near(start(d), 6.02, 1e-6), "then it follows the pointer, on hundredths");
        d.follow(at(196), seconds, by);
        check(d.landed().caught && near(start(d), 8.3333, 1e-6), "and is caught by an edge");
        // Alt: it stays where it is seen, and goes on from there a tenth as fast, on thousandths, caught by nothing.
        d.follow(at(196, true), seconds, by);
        check(d.fine() && !d.landed().caught && start(d) == 8.3333f, "Alt pressed while caught: it stays where it is seen, to the last digit");
        d.follow(at(208, true), seconds, by);
        check(near(start(d), 8.353, 1e-6), "and goes on from there a tenth as fast");
        d.follow(at(208), seconds, by);
        d.follow(at(210), seconds, by);
        check(d.fine() && !d.landed().caught && near(start(d), 8.357, 1.1e-3), "Alt let go before the button: the fine place stays, though an edge is near");
        d.follow(at(215), seconds, by);
        check(!d.fine() && d.landed().caught, "until the pointer really moves on");
        // A new drag knows nothing of the one before, let go with Alt still held near where this one goes.
        d.follow(at(60, true), seconds, nothing);
        d.begin(6., 0., holdOf(from, face, Part::whole));
        d.follow(at(62), seconds, nothing);
        check(!d.fine() && near(start(d), 6.03, 1e-6), "a drag after a fine one goes at full speed");
        // The view moves on by itself under a pointer held still at its edge: what is held goes with it.
        d.begin(6., 0., holdOf(from, face, Part::whole));
        d.follow(at(60), seconds, nothing);
        d.along(.5);
        d.follow({7.5, 60., 4., false}, seconds, nothing);
        check(near(start(d), 6.5, 1e-6), "the view moving on takes what is held along");
        d.follow({7.5, 60., 4., true}, seconds, nothing);
        for (int i = 1; i <= 10; ++i) {
            d.along(.05);
            d.follow({7.5 + i * .05, 60., 4., true}, seconds, nothing);
        }
        check(d.fine() && near(start(d), 7., 1e-6), "all of the way with Alt held too, or it would be left behind");
        for (int i = 1; i <= 10; ++i) {
            d.along(.05);
            d.follow({8. + i * .05, 60., 4., false}, seconds, nothing);
        }
        check(d.fine() && near(start(d), 7.5, 1e-6), "and Alt let go there, it is fine until the pointer itself moves");
        // How much further there is to go: the view need not move on past that.
        Rules short_;
        short_.last = 8.;
        d.begin(6., 0., holdOf(from, short_, Part::whole));
        d.follow(at(60), seconds, nothing);
        check(near(d.room(true), 2.) && near(d.room(false), 6.), "how far it can still go, either way");
        d.follow(at(600), seconds, nothing);
        check(d.room(true) == 0. && near(start(d), 8.) && near(d.room(false), 15.), "and nowhere once it is at its limit");
        // Shift takes along what follows, and with it other limits: the drag goes on under them from where the pointer is.
        d.begin(6., 0., holdOf(from, face, Part::whole));
        d.follow(at(240), seconds, nothing);
        check(near(start(d), 9.), "a drag as far as the pointer goes");
        d.limits(-1., 1.5);
        d.follow(at(240), seconds, nothing);
        check(near(start(d), 6.5) && d.room(true) == 0., "no further than all that goes along can, once it does");
        d.limits(-5., 100.);
        d.follow(at(240), seconds, nothing);
        check(near(start(d), 9.), "and where the pointer is again once it does not");
        // The switch off: nothing catches, and the steps are the same.
        Catch off = by;
        off.on = false;
        d.begin(6., 0., holdOf(from, face, Part::whole));
        d.follow(at(196), seconds, off);
        check(!d.landed().caught && near(start(d), 8.27, 1e-6), "with snapping off nothing catches it");
        d.follow(at(195), frames, off);
        check(near(start(d) * 300., std::round(start(d) * 300.), 1e-3) && std::fabs(start(d) * 30. - std::round(start(d) * 30.)) > .05, "and frames go in tenths");
        // The playhead, pressed for somewhere else on the ruler: it goes there at once, and is caught as a block is.
        const Times head{2.f, 0.f, 0.f};
        Rules moment{false};
        moment.last = 24.;
        d.begin(8.3, 498., holdOf(head, moment, Part::whole), 8.3 - head.start);
        d.follow({8.3, 498., 4., false}, seconds, by);
        check(near(head.start + d.landed().change, 8.3333, 1e-9), "the playhead goes to the pointer at the press, caught by an edge near it");
        d.begin(8.3123, 499., holdOf(head, moment, Part::whole), 8.3123 - head.start);
        d.follow({8.3123, 499., 4., true}, seconds, by);
        check(near(head.start + d.landed().change, 8.312, 1e-9), "or with Alt held just where the pointer is");
        d.follow({99., 5940., 4., false}, seconds, by);
        check(near(head.start + d.landed().change, 24., 1e-9), "and never past the scene's end");
    }

    // ---- Steps ----
    {
        const Rules face;
        const Times off{.83333f, 1.f, 0.f};
        check(near(moved(off, face, Part::whole, .1).start, .93, 1e-6) && near(moved(off, face, Part::whole, .1, nothing, 1000.).start, .933, 1e-6),
              "a plain drag lands on hundredths of a second, a fine one on thousandths");
        check(moved(off, face, Part::whole, .004) == off, "less than half a step leaves it as it is");
        check(near(moved(off, face, Part::whole, .1, nothing, stepsPerSecond(frames, false, true)).start, 28. / 30., 1e-6), "while times show as frames, on whole frames");
        check(stepsPerSecond(seconds, false, true) == 100. && stepsPerSecond(seconds, false, false) == 100. && stepsPerSecond(seconds, true, true) == 1000. &&
                  stepsPerSecond(frames, false, true) == 30. && stepsPerSecond(frames, false, false) == 300. && stepsPerSecond(sixty, true, true) == 600.,
              "the steps: hundredths and thousandths, frames and tenths of one");
        const auto end = moved(off, face, Part::end, 1.);
        check(near(end.start + end.length, 2.83, 1e-5) && end.start == off.start, "an end trimmed puts the end on the step, not the length");
    }

    // ---- Caught ----
    {
        const std::vector<Target> targets{{0., "the start"}, {8.3333, "Turning's end"}, {12., "Dance's end"}, {4.1, "the playhead"}};
        const double reach = reachOf(8., 60.);
        Catch by{true, &targets, nullptr, reach};
        const Rules face;
        const Times from{5.f, 2.f, 0.f};
        const auto whole = holdOf(from, face, Part::whole);
        check(near(reach, .13333) && reachOf(8., 4.) == .25 && near(reachOf(8., 600.), .01333), "caught within eight pixels, never more than a quarter of a second");
        auto l = land(3.3, whole, by, 100.);
        check(l.caught && l.name == "Turning's end" && l.at == 8.3333 && near(from.start + l.change, 8.3333, 1e-9), "moved near an edge, its start meets it exactly, off any step");
        l = land(1.27, whole, by, 100.);
        check(l.caught && near(from.start + from.length + l.change, 8.3333, 1e-9), "or its end does");
        const auto met = placed(from, face, Part::whole, l.change);
        check(near(met.start + met.length, 8.3333, 2e-6), "and the block's own numbers say so");
        l = land(3.0, whole, by, 100.);
        check(!l.caught && near(l.change, 3.), "out of reach, it is let be");
        l = land(-.85, whole, by, 100.);
        check(l.caught && l.name == "the playhead", "the playhead catches");
        l = land(-4.95, whole, by, 100.);
        check(l.caught && l.name == "the start" && near(from.start + l.change, 0., 1e-9), "and the timeline's start");
        Catch off = by;
        off.on = false;
        check(!land(3.3, whole, off, 100.).caught && near(land(3.3, whole, off, 100.).change, 3.3), "switched off, nothing does");
        // Two within reach: the nearer.
        const std::vector<Target> pair{{8.2, "far"}, {8.32, "near"}};
        by.targets = &pair;
        const std::vector<Target> turned{{8.32, "near"}, {8.2, "far"}};
        by.targets = &turned;
        const bool first = land(3.3, whole, by, 100.).name == "near";
        by.targets = &pair;
        check(first && land(3.3, whole, by, 100.).name == "near", "of two, the nearer, whichever comes first");
        // One that lies past a limit does not count.
        Rules stage;
        stage.least = leastStage;
        stage.last = 7.5;
        const std::vector<Target> past{{7.55, "past"}};
        by.targets = &past;
        const auto join = land(.6, holdOf(from, stage, Part::end), by, 100.);
        const std::vector<Target> before{{5.05, "before"}};
        by.targets = &before;
        const auto shortest = land(-3., holdOf(from, stage, Part::end), by, 100.);
        check(!join.caught && near(join.change, .5) && !shortest.caught && near(shortest.change, -1.9), "nothing past a limit catches, late or early");
        // Something near where it began does not hold it away from there.
        const std::vector<Target> beside{{5.05, "beside"}};
        by.targets = &beside;
        check(!land(0., whole, by, 100.).caught && !land(.01, whole, by, 100.).caught && land(.04, whole, by, 100.).caught, "an edge close by does not stop it being put back");
        // Touching something from the start, it lets go past the reach, and is caught again coming back.
        const std::vector<Target> touching{{5., "touching"}};
        by.targets = &touching;
        l = land(.1, whole, by, 100.);
        check(l.caught && l.change == 0. && !land(.2, whole, by, 100.).caught, "a block that meets another leaves it once out of reach");
        // Things win over frames.
        by.targets = &targets;
        check(near(land(3.3, whole, by, 30.).change + 5., 8.3333, 1e-9) && near(land(3.0, whole, by, 30.).change, 3.), "an edge within reach wins over the nearest frame");
    }

    // ---- Expressions by the hundred ----
    {
        // The start of the timeline, then blocks, two and two: one on its own, two that meet, and a crowd.
        std::vector<Target> targets{{0., "the start"}, {2., "blink"}, {2.1, "blink"}, {5., "a"}, {6., "a"}, {6., "b"}, {7.5, "b"}};
        for (int i = 0; i < 40; ++i) {
            targets.push_back({10. + i * .07, "many"});
            targets.push_back({10.11 + i * .07, "many"});
        }
        crowd(targets, 1);
        check(std::isinf(targets[0].alone) && near(targets[1].alone, 3.) && near(targets[2].alone, 2.9), "its own other end does not crowd a short block");
        check(near(targets[3].alone, 1.) && near(targets[4].alone, 1.5) && near(targets[5].alone, 1.), "nor does a block that begins where it ends");
        bool packed = true;
        for (std::size_t i = 7; i < targets.size(); ++i) packed = packed && targets[i].alone <= .07 + 1e-9;
        check(packed, "hundreds side by side do");
        Catch by{true, &targets, nullptr, reachOf(8., 60.), 24. / 60.};
        const Rules face;
        const Times from{5.f, .5f, 0.f};
        const auto hold = holdOf(from, face, Part::whole);
        int caught = 0;
        for (int i = 0; i < 200; ++i) caught += land(5.3 + i * .01, hold, by, 100.).caught;
        check(caught == 0, "and catch nothing while they are so close on the screen");
        by.reach = reachOf(8., 1200.);
        by.apart = 24. / 1200.;
        check(land(5.075, hold, by, 100.).caught, "zoomed in on, they do");
        by.reach = reachOf(8., 60.);
        by.apart = 24. / 60.;
        check(land(.97, hold, by, 100.).at == 6. && land(-3.05, hold, by, 100.).name == "blink" && land(-4.95, hold, by, 100.).name == "the start", "the rest catch as ever");
    }

    // ---- Beats ----
    {
        Beats beats{128.f, .42f};
        const double period = 60. / 128.;
        check(near(beats.period(), period) && near(beats.nearest(10.), .42 + std::round((10. - .42) / period) * period, 1e-6), "the beat nearest a time");
        check(beats.nearest(-3.) >= 0. && near(Beats{60.f, .9f}.nearest(0.), .9), "never one before the timeline's start");
        Catch by{true, nullptr, &beats, .1};
        const Times from{5.f, .5f, 0.f};
        Rules moment{false};
        const auto l = land(1.03, holdOf(from, moment, Part::whole), by, 100.);
        check(l.caught && l.by == Caught::beat && near(5. + l.change, beats.nearest(6.03), 1e-9), "a drag is caught by a beat");
        beats.perMinute = 0.f;
        check(!land(1.03, holdOf(from, moment, Part::whole), by, 100.).caught, "without a tempo there are none");

        // Tapped: every press a little off, as a hand is.
        std::vector<double> taps;
        const double wobble[]{.012, -.018, .006, .021, -.011, -.004, .015, -.02, .009, .003, -.013, .017};
        for (int i = 0; i < 12; ++i) taps.push_back(3.2 + i * .5 + wobble[i]);
        Beats found;
        check(beatsFromTaps(taps, found) && near(found.perMinute, 120., .8) && near(found.first, .2, .03), "tapped along to 120 a minute, the tempo and the first beat come out");
        check(!beatsFromTaps({1., 1.5, 2.}, found), "three taps are not enough");
        check(!beatsFromTaps({1., 1.1, 3., 3.2, 6.}, found) && !beatsFromTaps({1., 1., 1., 1.}, found) && !beatsFromTaps({9., 7., 5., 3.}, found), "nor are uneven ones, or ones all at once or going back");
    }

    // ---- The text of a time ----
    {
        check(timeText(12.4, seconds) == "12.40 s" && timeText(75.2, seconds) == "75.20 s", "seconds, as the number fields have them");
        check(timeText(.83333, seconds) == "0.833 s" && timeText(8.3333, seconds) == "8.333 s" && timeText(8.3316, seconds) == "8.332 s" && timeText(8.3302, seconds) == "8.33 s",
              "three decimals off the hundredths, two as good as on them");
        check(timeText(12.4, frames) == "372 f" && timeText(12.4, film) == "297.6 f" && timeText(.8333, frames) == "25 f", "frames, whole where they are whole");
        check(timeText(.35, seconds, true) == "+0.35 s" && timeText(-.35, seconds, true) == "-0.35 s" && timeText(-1e-7, seconds, true) == "+0.00 s", "a change has its sign, and nothing is never -0.00");
        // A time put on a step and kept to a pack's four decimals reads the same after.
        bool same = true;
        for (const auto& unit : {seconds, frames, sixty, film})
            for (int i = 0; i < 4000; ++i) {
                const double at = onStep(i * .0371, stepsPerSecond(unit, false, true));
                char kept[32];
                std::snprintf(kept, sizeof kept, "%.4f", static_cast<double>(static_cast<float>(at)));
                same = same && timeText(at, unit) == timeText(std::atof(kept), unit);
            }
        check(same, "saved to four decimals and read again, a time on a step says the same");
    }

    // ---- The ruler ----
    {
        const auto at = [](double pps, Unit unit) { return ticksFor(pps, 60., 6., unit); };
        check(near(at(60., seconds).step, 1.) && near(at(600., seconds).step, .1) && near(at(4., seconds).step, 30.), "labels at least sixty pixels apart, down to a tenth of a second");
        check(near(at(60., frames).step, 1.) && at(180., frames).parts * 1. / 30. > 0. && near(at(180., frames).step / at(180., frames).parts, 1. / 30.), "in frames, a mark for each once they have the room");
        bool sound_ = true;
        for (const auto& unit : {seconds, frames, sixty, film})
            for (double pps = 4.; pps <= 2400.; pps *= 1.13) {
                const auto t = at(pps, unit);
                sound_ = sound_ && t.parts >= 1 && (t.step * pps >= 60. || t.step >= 600.) && (t.parts == 1 || t.step / t.parts * pps >= 6. - 1e-9);
            }
        check(sound_, "and at every zoom neither labels nor marks crowd");
        check(near(at(2400., seconds).step, .1) && near(at(9600., seconds).step, .1), "no label is for less than a tenth of a second, however far in");
    }

    // ---- The view moving on at its edges ----
    {
        EdgeScroll edge;
        edge.begin(500., 100., 1000., 24.);
        check(edge.follow(600., 100., 1000., 24.) == 0., "in the middle the view stays");
        check(edge.follow(994., 100., 1000., 24.) > .7 && edge.follow(1400., 100., 1000., 24.) == 1. && edge.follow(80., 100., 1000., 24.) == -1., "near an edge, or past it, it moves on");
        edge.begin(990., 100., 1000., 24.);
        check(edge.follow(990., 100., 1000., 24.) == 0. && edge.follow(985., 100., 1000., 24.) == 0., "something picked up close to the edge does not set it off");
        check(edge.follow(998., 100., 1000., 24.) > 0., "going nearer the edge does");
        edge.follow(500., 100., 1000., 24.);
        check(near(edge.follow(990., 100., 1000., 24.), 14. / 24.), "as does coming back to it");
        edge.begin(110., 100., 1000., 24.);
        check(edge.follow(110., 100., 1000., 24.) == 0. && edge.follow(115., 100., 1000., 24.) == 0. && edge.follow(102., 100., 1000., 24.) < 0., "and the same at the left one");
    }

    // ---- Where a block is taken hold of ----
    {
        const auto wide = zonesOf(100., 200., 8., true);
        check(wide.at(103.) == Part::start && wide.at(150.) == Part::whole && wide.at(195.) == Part::end && wide.from == 100. && wide.to == 200., "a wide block has its handles inside");
        const auto thin = zonesOf(100., 110., 8., true);
        check(thin.at(95.) == Part::start && thin.at(100.) == Part::whole && thin.at(109.) == Part::whole && thin.at(113.) == Part::end && thin.from == 92. && thin.to == 118.,
              "a narrow one just outside, all of it left to move it by");
        check(zonesOf(100., 123., 8., true).from == 92. && zonesOf(100., 124., 8., true).from == 100., "narrow is less than three handles wide");
        // Blocks beside a narrow one: every end has a handle of its own.
        const auto beside = [](double x0, double x1, std::vector<std::pair<double, double>> others) {
            Room room;
            for (const auto& o : others) leaveRoom(room, x0, x1, o.first, o.second, 8.);
            return zonesOf(x0, x1, 8., true, room);
        };
        const auto between = beside(100., 118., {{0., 100.}, {118., 300.}});
        check(between.from == 100. && between.to == 118. && between.at(103.) == Part::start && between.at(109.) == Part::whole && between.at(115.) == Part::end,
              "between two that touch it, a narrow one's handles are inside it, a third each");
        const auto gap = beside(100., 118., {{0., 95.}, {200., 300.}});
        check(gap.from == 95. && gap.at(97.) == Part::start && gap.at(101.) == Part::whole && gap.to == 126. && gap.at(120.) == Part::end, "in a gap less than a handle wide it has the gap");
        const auto slim = beside(100., 110., {{80., 90.}, {120., 130.}});
        check(slim.from == 95. && slim.to == 115., "two narrow ones share the gap between them");
        const auto sliver = beside(100., 106., {{0., 100.}, {106., 300.}});
        check(sliver.at(100.) == Part::whole && sliver.at(105.9) == Part::whole && sliver.from == 100. && sliver.to == 106., "one too narrow for a third is moved from anywhere on it");
        const auto over = beside(100., 110., {{20., 300.}});
        check(over.from == 92. && over.to == 118., "lying over a long one it takes nothing of that one's handles, and has its own");
        const auto start = beside(100., 110., {{96., 300.}, {10., 105.}});
        check(start.from == 100. && start.to == 118., "unless that one's are just beside it");
        const auto last = beside(100., 110., {{20., 114.}, {40., 108.}});
        check(last.to == 110. && last.from == 92., "at either end");
        const auto action = zonesOf(100., 140., 8., false);
        check(action.at(100.) == Part::whole && action.at(140.) == Part::whole && action.from == 100. && action.to == 140., "an action is moved from anywhere on it");
        const auto order = layered({{1.f, 6.f}, {2.f, 1.f}, {0.f, 2.f}, {1.f, 9.f}});
        check(order == std::vector<std::size_t>({2, 3, 0, 1}), "blocks lie by their starts, the longer under the shorter");
    }

    // ---- A block's handles ----
    {
        Rules clip{true, true, 2.f};
        clip.plays = 8.;
        const Times from{5.f, 3.f, 1.25f, 2.f, .3f, .25f, .2f};
        const std::vector<Target> face{{6., "Meets the start of a face"}};
        const Catch by{true, &face, nullptr, .13};
        const auto only = [&](const Times& t, Times same) {
            // Everything but the one number stays as it was.
            same.blendIn = t.blendIn;
            same.blendOut = t.blendOut;
            same.loopBlend = t.loopBlend;
            return t == same;
        };
        auto t = moved(from, clip, Part::blendIn, .65, by);
        check(near(t.blendIn, 1.) && only(t, from) && t.blendOut == .25f && land(.65, holdOf(from, clip, Part::blendIn), by, 100.).by == Caught::target, "a blend in: caught like an edge where it ends, and nothing else changes");
        check(moved(from, clip, Part::blendIn, 9.).blendIn == 3.f && moved(from, clip, Part::blendIn, -9.).blendIn == 0.f, "never longer than its block, or less than nothing");
        t = moved(from, clip, Part::blendOut, -.3);
        check(near(t.blendOut, .55) && t.blendIn == .3f && only(t, from) && moved(from, clip, Part::blendOut, 9.).blendOut == 0.f && moved(from, clip, Part::blendOut, -9.).blendOut == 3.f, "a blend out the same, longer to the left");
        check(near(moved({5.f, 40.f, 0.f}, clip, Part::blendIn, 30.).blendIn, 10.), "nor longer than a blend may be");
        // A block shortened under its blend keeps the number, and its handle only makes it shorter.
        const Times shortened{5.f, .2f, 0.f, 1.f, .5f, .5f};
        check(moved(shortened, clip, Part::blendIn, 0.).blendIn == .5f && moved(shortened, clip, Part::blendIn, .2).blendIn == .5f && near(moved(shortened, clip, Part::blendIn, -.4).blendIn, .1), "one longer than its block is left so until it is made shorter");
        Rules round = clip;
        round.seam = 6.;
        round.mostLoopBlend = .5f;
        check(near(moved(from, round, Part::loopBlend, .2).loopBlend, .4) && near(moved(from, round, Part::loopBlend, 3.).loopBlend, .5) && moved(from, round, Part::loopBlend, -3.).loopBlend == 0.f, "a loop blend, up to a quarter of a time round");
        // The number itself lands on a step, wherever the block begins.
        const Times off{5.0037f, 3.f, 1.2537f, 2.f, .3f, .25f};
        check(near(moved(off, clip, Part::blendIn, .333).blendIn, .63, 1e-6) && near(moved(off, clip, Part::slip, -.4).in, 2.05, 1e-6) && near(moved(off, clip, Part::blendIn, .33, nothing, 30.).blendIn, 19. / 30., 1e-6),
              "it is the number that lands on a hundredth, or a frame, not the place on the timeline");

        // Which part of its file it plays: nothing on the timeline moves, and what plays goes with the hand.
        t = moved(from, clip, Part::slip, -.5);
        check(near(t.in, 2.25) && t.start == from.start && t.length == from.length && t.speed == from.speed, "a slip to the left starts it later in its file, as fast as it plays");
        check(moved(from, clip, Part::slip, 9.).in == 0.f && moved(from, clip, Part::slip, -9.).in == 8.f && !land(-1.02, holdOf(from, clip, Part::slip), by, 100.).caught, "from the file's start to its end, caught by nothing");
        Rules looped = clip;
        looped.loops = true;
        check(near(moved(from, looped, Part::slip, 1.).in, 7.25) && near(moved(from, looped, Part::slip, -4.).in, 1.25) && near(moved(from, looped, Part::slip, -3.5).in, .25), "one that loops goes round");
        Rules unknown = clip;
        unknown.plays = 0.;
        check(near(moved(from, unknown, Part::slip, -50.).in, 101.25), "with a file whose length is not known, as far as wanted");
        const Times beyond{5.f, 3.f, 9.f, 2.f};
        check(moved(beyond, clip, Part::slip, -1.).in == 9.f && near(moved(beyond, clip, Part::slip, .1).in, 8.8) && near(moved(beyond, looped, Part::slip, .1).in, 8.8), "one that starts past its file's end is left so until it is taken back");

        // How fast: the same part of the file over a new length.
        t = moved(from, clip, Part::stretch, 3.);
        check(near(t.length, 6.) && near(t.speed, 1.) && t.in == from.in && t.start == from.start, "stretched to twice its length it plays at half the speed");
        bool same = true;
        for (int i = -300; i < 2000; ++i) {
            const auto s = moved(from, clip, Part::stretch, i * .01);
            same = same && near(double(s.length) * s.speed, 6., 1e-4) && s.speed <= 8.f && s.speed >= .05f;
        }
        check(same && near(moved(from, clip, Part::stretch, -9.).speed, 8.) && near(moved({5.f, 3.f, 0.f, .1f}, clip, Part::stretch, 90.).speed, .05), "always the same part, no faster and no slower than a clip may go");
        check(land(1.03, holdOf({2.f, 3.f}, clip, Part::stretch), by, 100.).caught, "and caught by what its end comes near");
        for (const auto part : {Part::blendIn, Part::blendOut, Part::loopBlend, Part::slip, Part::stretch}) {
            Drag drag;
            const Hold hold = holdOf(from, looped, part);
            drag.begin(10., 600., hold);
            const auto away = placed(from, looped, part, drag.follow({9.7, 582., 4., false}, seconds, by).change);
            const auto back = placed(from, looped, part, drag.follow({10., 600., 4., false}, seconds, by).change);
            same = same && back == from && away != from;
        }
        check(same, "each of them dragged away and back where it was is as it was, to the last bit");
    }
    {
        // The end of a block that loops is caught where its file comes round.
        const Rounds rounds{6.5, 1.75};
        Catch by{true, nullptr, nullptr, .13};
        by.rounds = &rounds;
        const auto end = holdOf({5.f, 3.f}, Rules{}, Part::end);
        const auto l = land(2., end, by, 100.);
        check(l.caught && l.by == Caught::round && near(l.at, 10.) && near(l.change, 2.) && land(.31, end, by, 100.).at == 8.25 && !land(1., end, by, 100.).caught, "whole times round catch the end of a block that loops");
        check(near(rounds.nearest(0.), 6.5) && Rounds{}.nearest(3.) == 3., "never before its file has gone round once");
        // Taken to another lane it keeps its time while it is near it, unless something else is nearer.
        const std::vector<Target> beside{{5.1, "Meets a clip"}};
        Catch home{true, &beside, nullptr, .13};
        const auto whole = holdOf({5.f, 3.f}, Rules{}, Part::whole);
        check(near(land(.25, whole, home, 100.).change, .25) && (home.home = .27, land(-.2, whole, home, 100.).by == Caught::home) && land(-.2, whole, home, 100.).change == 0. && near(land(.3, whole, home, 100.).change, .3) &&
                  near(land(.09, whole, home, 100.).change, .1) && land(.03, whole, home, 100.).change == 0.,
              "a block taken to another lane is held at the time it had, unless something else is nearer");
        // The playhead passes everything there is, so what is close together lets it by.
        std::vector<Target> all{{0., "a"}, {4., "b"}, {4., "c"}, {4.1, "d"}, {9., "e"}};
        apart(all);
        check(near(all[0].alone, 4.) && near(all[1].alone, .1) && near(all[2].alone, .1) && near(all[3].alone, .1) && near(all[4].alone, 4.9), "scrubbing, a place has the room to the next one, however many things begin or end at it");
    }

    // ---- Still to come, on the same pieces ----
    {
        const std::vector<Target> beat{{6., "a face's start"}};
        const Catch by{true, &beat, nullptr, .13};
        // A group: every edge may be caught, the earliest stops the lot, and each moves by the one change.
        const std::vector<Times> group{{1.f, 1.f, 0.f}, {3.f, .5f, 0.f}, {4.f, 2.f, 0.f}};
        Hold all{{}, -1., lastSecond - 6.};
        for (const auto& t : group) {
            all.edges.push_back(t.start);
            all.edges.push_back(double(t.start) + t.length);
        }
        const auto change = land(2.45, all, by, 100.).change;
        check(near(change, 2.5) && near(land(-5., all, nothing, 100.).change, -1.) && near(placed(group[2], Rules{}, Part::whole, change).start, 6.5),
              "a group: caught by any of its edges, stopped by its earliest, and moved as one");
    }

    std::printf(failures ? "%d FAILED\n" : "All timeline drag tests passed.\n", failures);
    return failures ? 1 : 0;
}
