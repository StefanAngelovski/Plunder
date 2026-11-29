# Scraper tests

`tests/run.sh` builds `ScraperTests.cpp` natively and runs every site
definition (`src/scraper/*/…Scraper.cpp`) against saved copies of real pages in
`fixtures/`. It needs g++, gcc and the SDL2, SDL2_ttf and json-c headers
(`libsdl2-dev libsdl2-ttf-dev libjson-c-dev`). CI runs it on every push
(`.github/workflows/tests.yml`).

Each expected value was checked against the saved page itself, not against
what an earlier scraper returned.

## When a site changes its layout

1. Re-save the affected page(s), e.g.

   ```sh
   curl -fsSL -A "Mozilla/5.0" https://hexrom.com/roms/gameboy-advance/ -o tests/fixtures/hexrom/list_gba.html
   ```

2. Run `tests/run.sh`. Failures name the value that's now missing or wrong.
3. Fix the selectors in that site's definition, and update expected values
   that legitimately changed (counts, titles on the page).

| Fixture | Page |
|---|---|
| `hexrom/consoles.html` | https://hexrom.com/rom-category/ |
| `hexrom/list_gba.html` | https://hexrom.com/roms/gameboy-advance/ |
| `hexrom/details_firered.html` | https://hexrom.com/pokemon-fire-red/ |
| `hexrom/download_firered.html` | https://hexrom.com/pokemon-fire-red/download/ |
| `hexrom/search_minish.html` | https://hexrom.com/?s=minish |
| `romspedia/consoles.html` | https://www.romspedia.com/roms |
| `romspedia/list_gba.html` | https://www.romspedia.com/roms/gameboy-advance |
| `romspedia/search_pokemon.html` | https://www.romspedia.com/search?search_term_string=pokemon |
| `romspedia/details_emerald.html` | https://www.romspedia.com/roms/gameboy-advance/pokemon-emerald-usa |
| `romspedia/download_emerald.html` | https://www.romspedia.com/roms/gameboy-advance/pokemon-emerald-usa/download |
| `github/releases.html` | https://github.com/StefanAngelovski/Plunder/releases/ |
| `archive/search_gba.json` | https://archive.org/advancedsearch.php?q=(emulator:(gba)) AND mediatype:software AND NOT access-restricted-item:true&fl[]=identifier&fl[]=title&fl[]=emulator&fl[]=item_size&rows=48&page=1&sort[]=downloads desc&output=json |
| `archive/item_game.json` | https://archive.org/metadata/pokemon-fire-red-version_202308 |
| `archive/item_pack_neogeo.json` | https://archive.org/metadata/neo-geo-aes-romset |
| `archive/item_pack_1g1r.json` | https://archive.org/metadata/hearto-1g1r-collection (login-only pack) |
| `archive/zip_listing.html` | https://archive.org/download/cylums-sega-genesis-rom-collection/Cylum%27s%20Sega%20Genesis%20ROM%20Collection%20%2802-16-2021%29.zip/ (first 40 rows kept) |
