#include "slots.hpp"
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
using namespace ruina;
std::string read(const std::string &file) {
  std::ifstream f(file, std::ios::binary | std::ios::ate);
  auto n = f.tellg();
  check(n > 0 && n < 32 * 1024 * 1024, "file size");
  std::string s(size_t(n), 0);
  f.seekg(0);
  check(bool(f.read(s.data(), n)), "file read");
  return s;
}
int main(int argc, char **argv) {
  try {
    std::string root = argc > 1 ? argv[1] : "work/bake";
    auto b = read(root + "/boot.bin"), p = read(root + "/pages.bin"),
         identity = read(root + "/identity.bin");
    VM vm(b, p, identity, 42);
    DiskSlots slots(root + "/saves");
    Input in;
    try {
      while (vm.ticks < 50000) {
        vm.tick(in);
        in = {};
        if (vm.wait == Wait::Run || vm.wait == Wait::Time)
          continue;
        std::cout << "tick " << vm.ticks << " map " << vm.w.map << " pos "
                  << vm.w.x << "," << vm.w.y << " page " << vm.lastPage
                  << " pc " << vm.lastPC << " wait " << int(vm.wait) << " id "
                  << vm.token << " v2 " << vm.w.var(2) << " sex "
                  << int(vm.w.sw(2)) << " face " << vm.w.var(10) << " party "
                  << (vm.w.party.empty() ? 0 : vm.w.hero()) << " lang "
                  << vm.language << " rng " <<vm.w.draws<<" hp "<<(vm.w.party.empty()?0:vm.w.actors.at(vm.w.hero()).values[2])<<" foe "<<vm.fight.totalHp()<<" round "<<vm.fight.round<<" gold "<<vm.w.gold<<"\n";
 if(vm.wait==Wait::Battle){
   int aid = vm.fight.actorIdx < vm.w.party.size() ? vm.w.party[vm.fight.actorIdx] : vm.w.hero();
   std::cout<<"actor "<<aid<<" 0 attack 1 guard"<<(vm.fight.escape&&vm.fight.plans.empty()?" 2 escape":"")<<" 3 skill 4 item\n";
   for(size_t i=0;i<vm.fight.foes.size();i++)if(vm.fight.foes[i].present())
     std::cout<<"foe "<<i<<" enemy "<<vm.fight.foes[i].enemy<<" hp "<<vm.fight.foes[i].hp<<"\n";
 }
 if(vm.wait==Wait::Shop){
   std::cout<<"shop "<<vm.shop.type<<" items";
   for(int id:vm.shop.items)std::cout<<" "<<id;
   std::cout<<"\n";
 }
        std::cout << vm.text << "\n";
        for (auto &o : vm.choices())
          if (o.id != 4)
            std::cout << o.id << " " << o.text << "\n";
        std::cout.flush();
        if (vm.wait == Wait::Title)
          return 0;
        std::string line;
        if (!std::getline(std::cin, line))
          return 0;
        in.token = vm.token;
        if (line == "idle")
          continue;
        if (line.size() == 2 && line[1] >= '0' && line[1] <= '5' &&
            (line[0] == 'S' || line[0] == 'R' || line[0] == 'F')) {
          U slot = line[1] - '0';
          try {
            if (line[0] == 'S')
              Save::write(slots, vm, slot, U(std::time(nullptr)));
            else
              Save::load(slots, vm, slot, line[0] == 'F');
            std::cout << "slot ok " << slot << "\n";
          } catch (const std::exception &err) {
            std::cout << "slot refused " << err.what() << "\n";
          }
          in = {};
          continue;
        }
        if (line == "L" || line == "L+A") {
          in.language = true;
          in.confirm = true;
          in.choice = 0;
        } else if (line.size() == 1 &&
                   std::string("dlru").find(line) != std::string::npos)
          in.dir = int(std::string("dlru").find(line));
        else if (line.size() >= 3 && line.size() <= 4 && line.rfind("0 ", 0) == 0 &&
                 line.find_first_not_of("0123456789", 2) == std::string::npos) {
          in.choice = 0;
          in.target = std::stoi(line.substr(2));
        } else if (line.rfind("3 ", 0) == 0 || line.rfind("4 ", 0) == 0) {
          std::istringstream ss(line);
          int ch = 0, sk = 0, tgt = -1;
          ss >> ch >> sk;
          if (ss >> tgt)
            in.target = tgt;
          in.choice = ch;
          in.skill = sk;
        } else if (line.rfind("buy ", 0) == 0 || line.rfind("sell ", 0) == 0) {
          std::istringstream ss(line);
          std::string cmd;
          int id = 0, qty = 1;
          ss >> cmd >> id;
          if (ss >> qty)
            in.number = qty;
          in.choice = cmd == "buy" ? 0 : 1;
          in.target = id;
        } else if (line.rfind("num ", 0) == 0) {
          in.confirm = true;
          in.number = std::stoi(line.substr(4));
        } else if (line == "B")
          in.cancel = true;
        else if (line == "A")
          in.confirm = true;
        else if (line == "stale") {
          --in.token;
          in.confirm = true;
          in.choice = 0;
        } else if (line.rfind("name ", 0) == 0) {
          in.name = line.substr(5);
          in.confirm = true;
        } else if (line.size() == 1 && line[0] >= '0' && line[0] <= '3')
          in.choice = line[0] - '0';
        else
          throw std::runtime_error("input");
      }
      throw std::runtime_error("tick limit");
    } catch (...) {
      std::cerr << "page " << vm.lastPage << " pc " << vm.lastPC << " op "
                << vm.lastOp << "\n";
      throw;
    }
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
