#pragma once
// EA, Ubisoft, itch.io (and Steam, Epic, GOG, Humble, Amazon, Battle.net) games through Lutris,
// where the user signs in to each store and keeps the Wine / Proton set-up. Plunder reads
// Lutris's database (<data>/pga.db, SQLite): service_games is what each store's account owns,
// games what Lutris installed. Play is lutris:rungameid/<id>.
// Needs SQLite: built where PLUNDER_HAVE_SQLITE is set (the Linux desktop build); elsewhere
// ReadLutris finds nothing.
#include <string>
#include <vector>

#include "StoreGame.h"

namespace Stores {

// Lutris's data folders that hold a pga.db: $XDG_DATA_HOME/lutris (or ~/.local/share/lutris)
// and the Flatpak's.
std::vector<std::string> LutrisDataDirs(const std::string& home, const char* xdgDataHome);

// The games of one Lutris data folder. `coverDirs`: where Lutris keeps cover art (<slug>.jpg).
std::vector<StoreGame> ReadLutris(const std::string& dataDir, const std::vector<std::string>& coverDirs);

// Lutris's service name to ours ("egs" -> "epic", "ea_app" -> "ea", "itchio" -> "itch", ...);
// "" for services that aren't stores (local apps, emulators, lutris.net).
std::string LutrisStoreOf(const std::string& service);

}  // namespace Stores
