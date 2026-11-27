#pragma once

namespace presenter {
// An empty inventory is also a successful retry after an interrupted delete.
// Ambiguous inventories must never be erased wholesale.
template<class Address, class Read, class Match, class Erase>
bool removeSingleBond(Read read, Match expected, Erase erase) {
  Address address{};
  const int count = read(address);
  if (count == 0) return true;
  return count == 1 && expected(address) && erase(address) && read(address) == 0;
}
}
