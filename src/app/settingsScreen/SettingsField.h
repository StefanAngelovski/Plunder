#pragma once
// A text field in the UI kit's glass look (like SearchBar::renderField), shared by the Settings
// sub-screens that type things: ROM folders' path, the Internet Archive login, Vimm's session code.
#include <string>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

namespace SettingsField {

// Draws the field filling `f`: the text (or the placeholder, dimmed), a caret while editing, the
// focus ring when focused or editing. frontEllipsis keeps a long text's end in view ("…/ROMs/GBA").
// touchId >= 0: tapping it registers that id.
void Draw(SDL_Renderer* r, SDL_Rect f, const std::string& text, const std::string& placeholder, bool focused, bool editing,
          bool frontEllipsis = false, int touchId = -1);
// The field's height on the current size class.
int Height();
// `text` cut at the front to fit maxWidth: "…/Games/ROMs/GBA".
std::string EllipsizeFront(TTF_Font* font, const std::string& text, int maxWidth);

}  // namespace SettingsField
