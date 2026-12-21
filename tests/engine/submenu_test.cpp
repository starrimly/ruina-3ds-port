#include "vm.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

using namespace ruina;

namespace {
std::string readFile(const char *file) {
  std::ifstream f(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

void settle(VM &vm) {
  for (int i = 0; i < 300 && (vm.wait == Wait::Run || vm.wait == Wait::Time); ++i)
    vm.tick();
  check(vm.wait != Wait::Run && vm.wait != Wait::Time, "submenu did not settle");
}

void send(VM &vm, int choice = -1, bool cancel = false) {
  Input in;
  in.token = vm.token;
  in.choice = choice;
  in.confirm = !cancel && choice < 0;
  in.cancel = cancel;
  vm.tick(in);
  settle(vm);
}

void open(VM &vm) {
  // A single Shift edge, even halfway through the long parallel listener.
  const U oldToken = vm.token;
  Input shift;
  shift.token = oldToken;
  shift.key = 7;
  vm.tick(shift);
  for (int i = 0; i < 12 && vm.wait == Wait::End; ++i)
    vm.tick();
  settle(vm);
  check(vm.wait == Wait::Text && vm.lastPage == vm.commonEventPage(108) &&
            vm.text.find("TTEXP") != std::string::npos, "missing native submenu");
  check(vm.token != oldToken && !vm.stack.empty(), "submenu has no foreground stack");
  send(vm);
  check(vm.wait == Wait::Choice && vm.choices().size() == 4 && vm.canCancelChoice(),
        "native submenu choices");
  vm.tick(shift);
  check(vm.wait == Wait::Choice, "stale Shift crossed a choice");
}
} // namespace

int main() try {
  auto boot = readFile("work/bake/boot.bin"), pages = readFile("work/bake/pages.bin"),
       id = readFile("work/bake/identity.bin");
  for (int origin = 0; origin < 4; ++origin) {
    VM vm(boot, pages, id, 42);
    bool choseOrigin = false;
    for (int i = 0; i < 1000 && vm.wait != Wait::End; ++i) {
      Input in;
      in.token = vm.token;
      in.confirm = true;
      in.choice = choseOrigin ? 0 : origin;
      if (vm.wait == Wait::Choice)
        choseOrigin = true;
      vm.tick(in);
    }
    check(vm.w.map == 23 && vm.wait == Wait::End && vm.w.sw(5) && vm.w.sw(79),
          "expected natural cave entrance");
    const U x = vm.w.x, y = vm.w.y;
    for (int n = 0; n < origin; ++n)
      vm.tick();
    for (int n = 0; n < 3; ++n) {
      open(vm);
      if (n == 1) {
        send(vm, 1); // Information
        check(vm.wait == Wait::Text && vm.text.find("TTEXP") != std::string::npos,
              "information page");
        send(vm);
        check(vm.wait == Wait::Choice && vm.choices().size() == 2, "character info option");
        send(vm, -1, true);
        check(vm.wait == Wait::Text, "return to native submenu");
        send(vm);
        check(vm.wait == Wait::Choice && vm.choices().size() == 4, "restored submenu");
      } else if (n == 2) {
        send(vm, 2); // Settings is a nested common event, not a native overlay.
        check(vm.wait == Wait::Choice && vm.lastPage == vm.commonEventPage(84) &&
                  vm.stack.size() >= 2, "settings call chain");
        send(vm, -1, true);
        check(vm.wait == Wait::Text && vm.lastPage == vm.commonEventPage(108),
              "settings did not return to submenu");
        send(vm);
        check(vm.wait == Wait::Choice && vm.choices().size() == 4, "restored settings parent");
      }
      send(vm, -1, true);
      check(vm.wait == Wait::End && vm.stack.empty(), "cancel did not return to exploration");
      for (int i = 0; i < n * 7; ++i)
        vm.tick();
      check(vm.wait == Wait::End && vm.w.map == 23 && vm.w.x == x && vm.w.y == y,
            "submenu reopened or moved cursor");
    }
    vm.w.sw(79) = 0;
    Input shift;
    shift.token = vm.token;
    shift.key = 7;
    vm.tick(shift);
    vm.w.sw(79) = 1;
    for (int i = 0; i < 30; ++i)
      vm.tick();
    check(vm.wait == Wait::End, "disabled Shift leaked across listener restart");
  }
  std::cout << "Parallel Shift listener, native submenu and nested information passed for all origins\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << "submenu_test failed: " << e.what() << "\n";
  return 1;
}
