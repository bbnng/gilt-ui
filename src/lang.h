#ifndef GILTUI_LANG_H
#define GILTUI_LANG_H

// GiltUI's texts in the player's language. Every language is one file, vdata/giltui/languages/<name>.txt
// (UTF-8), found the way the game finds its files, so another mod folder can bring its own version of it:
//
//   Language   { "name" "Deutsch" }
//   Interface  { "English text" "The same in this language" ... }
//   Objectives { "quest | stage" "Short objective" ... }
//   Items      { "item_classname" "Description" ... }
//
// The English text is the key of an interface text. Capitals do not matter: a text GiltUI draws in capitals
// comes out in capitals. "%d" stands for any number, "%s" for a name. What a file leaves out stays English.
// english.txt is read first, so the English texts can be changed as well.
//
// UiCanvas looks up every text it draws or measures. Only texts put together from a name and a sentence
// need fill(), and letters a language does not share with English need upper()/lower()/tracked().

#include <cstdint>
#include <initializer_list>
#include <string>

struct BLSE_HostAPI;

namespace giltui {
namespace lang {

// `wanted`: a language's file name ("german"), or "auto": the one set in blse.ini, else the language of the
// game's own texts. Returns true if another language (or another version of it) is in use now.
bool load(const BLSE_HostAPI* host, const std::string& wanted);
bool ready(); // the game's files could be read
// For tests: from texts. `code` is the language's file name.
void load_texts(const std::string& code, const std::string& english, const std::string& other, bool game_english = true);

// What a language file calls itself ("Deutsch"), empty if it does not say.
std::string name_in(const std::string& file);
bool valid_name(const std::string& s); // a language's file name without .txt: letters, digits, _ and -

const std::string& code();        // "english", "german", ...
uint32_t generation();            // counts up whenever the texts change
bool game_is_english();           // the game's own texts are English

// The text in the player's language, or the text itself. The pointer stays valid until the next frame.
const char* tr(const char* text);
std::string tr(const std::string& text);
// A text with names in it: fill("Sold %s (%s)", {name, price}).
std::string fill(const char* text, std::initializer_list<std::string> parts);
// Once a frame: forgets looked-up texts if there are too many.
void trim_cache();

std::string upper(const std::string& s);
std::string lower(const std::string& s);
std::string search_key(const std::string& s); // small letters for searching: Turkish i with and without a dot are one
// "Quest" -> "Q U E S T", translated and in capitals. Chinese characters stay together.
std::string tracked(const std::string& s);
// Bytes of a game file or of the game's memory as UTF-8 (translated games use the old Windows code pages).
std::string from_game(const std::string& bytes);
// Not longer than `bytes`, without cutting a character in half.
std::string cut(const std::string& s, size_t bytes);

// Null if neither the language nor the English file has one. The English one only counts where the game is
// English too: its own text in the player's language is better than GiltUI's in English.
const std::string* objective(const std::string& quest, int stage);
const std::string* item(const std::string& classname);

// The face that has the letters of `text` (the faces for titles and for special replies lack some).
const char* face_for(const char* text, const char* face);
bool has_chinese(const char* text);

// Called before the first Chinese text is measured or drawn: registers the font, true if it is there.
void set_chinese_font_loader(bool (*loader)());

// ---- what a translated game calls things (its own files are read; an English game needs none of this)
// "Brujah" for that clan's name in the game's language (without spaces around it); other names as they are.
std::string english_clan(const std::string& name);
// The game's own name of a stat ("celerity"), empty in an English game.
std::string game_stat(const std::string& internal_name);
// The kind of a line in the game's message area: 1 an effect or a Discipline, 2 another notice, 0 not known here.
int notice_kind(const std::string& line);
void read_game_names(const std::string& strings_txt, const std::string& stats_txt); // load() does this

// "german" for German text and so on ("english" when unsure), from the raw bytes of a game file.
std::string detect(const std::string& game_text);

} // namespace lang
} // namespace giltui

#endif
