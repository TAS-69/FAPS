// What first person asks of the free camera, on the lens tests' pretend game (lens_tests.cpp, taken in whole: its own
// run first, then these): a view put on a character's head (camera::ride) is not held within reach of where the free
// camera began, as every other directed view still is, and flying on from it may come back but never go further; and
// what the stage is told before it lets directed cameras nearer to heads (camera::keepingClose) is true only while
// keeping is switched on, the lens step is routed and the game's hide flag has been seen set and cleared.
// ride_tests.exe - in the lens tests' own folder, as it reads the same FAPS.ini beside itself.
#define main lensMain
#include "lens_tests.cpp"
#undef main

int main() {
    char name[] = "ride_tests", mode[] = "alone";
    char* arguments[]{name, mode, nullptr};
    // The lens tests' own run leaves the free camera with the view, keeping switched on and the flag cleared.
    if (const int failed = lensMain(2, arguments)) return failed;

    check(camera::keepingClose(), "keeping on, the lens step routed and the flag seen cleared: close characters are kept");
    camera::keepCloseCharacters(false);
    check(!camera::keepingClose(), "switched off: not kept");
    camera::keepCloseCharacters(true);
    check(!camera::keepingClose() && starts(camera::keepCloseStatus(), "on"), "switched on again, nothing seen yet: on, but not yet seen to work");
    check(composes(filmed, false, 0) && !camera::keepingClose(), "the game's flag found clear already is no sign of it working");
    check(composes(filmed, true, 0) && camera::keepingClose(), "the game's flag set and cleared: kept, and seen to work");

    // A view a hundred metres from where the free camera began (the game's own camera stands at gameAt).
    camera::stop();
    check(takeView(), "a scene starts: the free camera has the view, where the game's stands");
    const std::array<float, 3> distant{gameAt[0] + 100.f, gameAt[1], gameAt[2]}, ahead{0.f, 0.f, 1.f}, above{0.f, 1.f, 0.f};
    camera::aim(distant, ahead, above);
    frame();
    check(near3(posed.position, gameAt[0] + camera::reach, gameAt[1], gameAt[2]), "a director's view is held within reach of where the free camera began");
    camera::ride(distant, ahead, above);
    frame();
    std::array<float, 3> eye{}, forward{}, up{};
    check(near3(posed.position, distant[0], distant[1], distant[2]) && camera::view(eye, forward, up) && near3(eye.data(), distant[0], distant[1], distant[2]),
          "a view riding a head is put where the head is, however far that is");
    // Flown on from there, away from where it began: it may slide round, never further off.
    camera::Controls controls;
    controls.forward = 1.f;
    float furthest = 0.f;
    for (int i = 0; i < 60; ++i) {
        camera::fly(controls, 1.f / 60.f);
        frame();
        furthest = (std::max)(furthest, std::hypot(posed.position[0] - gameAt[0], posed.position[1] - gameAt[1], posed.position[2] - gameAt[2]));
    }
    check(furthest < 100.01f && posed.position[2] > gameAt[2] + .5f, "flown on from there, the view moves but never further from where it began");
    camera::aim({gameAt[0] + 2.f, gameAt[1] + 1.f, gameAt[2] + 2.f}, ahead, above);
    frame();
    check(near3(posed.position, gameAt[0] + 2.f, gameAt[1] + 1.f, gameAt[2] + 2.f), "and comes back as any view does");
    // What is not a place leaves the view as it is.
    camera::ride({std::nanf(""), 0.f, 0.f}, ahead, above);
    frame();
    check(near3(posed.position, gameAt[0] + 2.f, gameAt[1] + 1.f, gameAt[2] + 2.f), "a head that is nowhere moves nothing");
    camera::stop();
    camera::ride(distant, ahead, above);
    frame();
    check(near3(posed.position, gameAt[0], gameAt[1], gameAt[2]), "nor does a view ride anything once the game has its camera back");

    DeleteFileW(config::shipped().c_str());
    std::printf("%s: %s\n", "Riding a head", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
