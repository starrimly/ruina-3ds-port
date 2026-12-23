#pragma once
#include <exception>

template<class Work, class Recover>
bool guardDevice(Work work, Recover recover) {
  try {
    work();
    return true;
  } catch (const std::exception &e) {
    recover(e.what());
  } catch (...) {
    recover("unknown exception");
  }
  return false;
}
