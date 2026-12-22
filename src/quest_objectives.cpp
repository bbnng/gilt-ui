#include "quest_objectives.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace giltui {

namespace {

struct CuratedObjective {
    const char* quest; // lowercase internal quest title
    int stage;
    const char* text;  // crisp single-line Skyrim-style objective
};

// Complete hand-authored short objectives for all 281 active stages across VTMB + Unofficial Patch Plus.
const CuratedObjective kBuiltinObjectives[] = {
    // ======================== SANTA MONICA ========================
    // Arthur Knox (A Bounty For The Hunter)
    {"arthur knox", 1,  "Look for Carson at Santa Monica Suites, Apt. 1"},
    {"arthur knox", 2,  "Investigate the tattoo parlor for clues to Carson"},
    {"arthur knox", 3,  "Report back to Arthur Kilpatrick"},
    {"arthur knox", 4,  "Collect your payment from Arthur Kilpatrick"},
    {"arthur knox", 6,  "Visit Stan Gimble's prosthetic studio on Main Street"},

    // Bail Jumper (Jumpin' The Bail)
    {"bail jumper", 1,  "Search Marian Murietta's apartment above the pawnshop"},
    {"bail jumper", 2,  "Report Durbin's whereabouts to Arthur Kilpatrick"},

    // Knox Asian (The Hunted Hunter)
    {"knox asian", 1,   "Investigate the license Knox gave you"},
    {"knox asian", 2,   "Hunt down the Asian vampire in Santa Monica"},
    {"knox asian", 3,   "Return to Knox with news of the Asian vampire"},
    {"knox asian", 5,   "Confront Knox or Bertram about the setup"},
    {"knox asian", 7,   "Investigate Foxy Boxes using the key card"},
    {"knox asian", 9,   "Search the Medical Center morgue for Virgil Crumb"},
    {"knox asian", 10,  "Search the Medical Center morgue for Virgil Crumb"},

    // Lily (Thinned Blood)
    {"lily", 1,         "Check the Surfside Diner for signs of Lily"},
    {"lily", 2,         "Search the Santa Monica blood bank for Lily"},
    {"lily", 3,         "Return to E on the Santa Monica beach"},
    {"lily", 7,         "Check Arthur's Krime-Puter for the bail bond"},
    {"lily", 9,         "Locate Rolf Toten's red Lightningbird '77"},
    {"lily", 11,        "Locate Rolf Toten's red Lightningbird '77"},

    // Release the Spirit (Spiritual Release)
    {"release the spirit", 1, "Find a way to free the spirit in Ocean House"},

    // Werewolf Blood (Bloody Mess)
    {"werewolf blood", 1, "Retrieve the werewolf blood from the Medical Clinic"},
    {"werewolf blood", 2, "Place the werewolf blood in your haven mailbox"},
    {"werewolf blood", 3, "Check your haven email and mailbox for a reward"},

    // Danielle (Replanting A Lily)
    {"danielle", 1,     "Find a replacement blood donor for Vandal"},
    {"danielle", 2,     "Report back to Vandal at the blood bank"},
    {"danielle", 4,     "Report back to Vandal at the blood bank"},
    {"danielle", 5,     "Find another blood donor for Vandal"},
    {"danielle", 7,     "Report back to Vandal at the blood bank"},

    // Morphine (The Pain Of Being Mercurio)
    {"morphine", 1,     "Acquire morphine for Mercurio"},
    {"morphine", 2,     "Bring the morphine to Mercurio"},

    // Serial (Carnival Of Death)
    {"serial", 1,       "Investigate the remains on Santa Monica Pier"},
    {"serial", 2,       "Follow the trail of the Santa Monica killer"},
    {"serial", 3,       "Investigate the serial killer's trail further"},
    {"serial", 4,       "Search the murder scene for clues"},
    {"serial", 5,       "Search the murder scene for clues"},
    {"serial", 6,       "Track down the escaped serial killer"},
    {"serial", 7,       "Investigate Brothers Salvage in Santa Monica"},
    {"serial", 11,      "Watch for further signs of the serial killer"},

    // Muddy (Mudd Hunt)
    {"muddy", 1,        "Look for Muddy Mike at Skyeline Apartments, 2A"},
    {"muddy", 2,        "Search the abandoned warehouse across from the bar"},
    {"muddy", 3,        "Investigate the Luckee Star motel using the key"},

    // Mercurio (Wherefore Art Thou, Mercurio?)
    {"mercurio", 1,     "Meet Prince LaCroix's agent Mercurio in Santa Monica"},

    // Astrolite (Surf's Up)
    {"astrolite", 1,    "Retrieve the Astrolite from the beach house"},
    {"astrolite", 2,    "Return the Astrolite to Mercurio"},
    {"astrolite", 4,    "Retrieve the Astrolite from the beach house"},
    {"astrolite", 5,    "Return the Astrolite to Mercurio"},
    {"astrolite", 6,    "Search Mercurio's apartment for your next step"},

    // Warehouse (Explosive Beginning)
    {"warehouse", 1,    "Plant the Astrolite at the Sabbat warehouse"},
    {"warehouse", 2,    "End the feud between Therese Voerman and Bertram Tung"},
    {"warehouse", 3,    "Meet Bertram Tung in the oil tank near The Asylum"},
    {"warehouse", 4,    "Report the warehouse destruction to Bertram Tung"},
    {"warehouse", 6,    "End the feud between Therese Voerman and Bertram Tung"},
    {"warehouse", 7,    "Report to Prince LaCroix at Venture Tower Downtown"},
    {"warehouse", 8,    "Plant the Astrolite at the warehouse undetected"},

    // Hotel (The Ghost Haunts At Midnight)
    {"hotel", 1,        "Retrieve the spirit's pendant from the Ocean House"},
    {"hotel", 2,        "Bring the Ocean House pendant to Therese"},
    {"hotel", 4,        "Return to The Asylum later to speak with Therese"},
    {"hotel", 5,        "Return to The Asylum later to speak with Therese"},

    // Slashterpiece (Slashterpiece)
    {"slashterpiece", 1, "Slash the paintings and steal the charity box at Gallery Noir"},
    {"slashterpiece", 3, "Investigate the break-in at Gallery Noir"},
    {"slashterpiece", 4, "Investigate the break-in at Gallery Noir"},

    // Diner (Bad Blood)
    {"diner", 1,        "Meet Jeanette at the Surfside Diner"},

    // Tourette (Sibling Rivalry)
    {"tourette", 1,     "Rush to The Asylum to save Jeanette from Therese"},
    {"tourette", 2,     "Return to Therese at The Asylum"},

    // Bloodhunt (Out For Blood)
    {"bloodhunt", 1,    "Escape Santa Monica and reach the waiting cab"},

    // Ming (Ming Must Die!)
    {"ming", 1,         "Retrieve the sarcophagus key from Ming-Xiao"},
    {"ming", 2,         "Kill Ming-Xiao at the Golden Temple"},
    {"ming", 3,         "Kill Ming-Xiao at the Golden Temple"},
    {"ming", 4,         "Confront Ming-Xiao in her inner sanctum"},
    {"ming", 7,         "Kill Ming-Xiao at the Golden Temple"},
    {"ming", 8,         "Kill Ming-Xiao at the Golden Temple"},

    // Strauss (The Regent's Riddle)
    {"strauss", 1,      "Find Regent Strauss in Downtown Los Angeles"},

    // BertramCD (Missing Data)
    {"bertramcd", 1,    "Recover Bertram's lost data CD from the warrens"},
    {"bertramcd", 2,    "Return the data CD to Bertram Tung in Santa Monica"},
    {"bertramcd", 4,    "Speak with Bertram Tung in Santa Monica"},

    // Heather (Trick Or Treatment)
    {"heather", 1,      "Tend to the dying girl in the Santa Monica clinic"},

    // Copper (Daydream Believer)
    {"copper", 1,       "Sell Copper what he wants on the beach"},

    // Trip Drugs (Drug Trip)
    {"trip drugs", 1,   "Steal the drug box from the Santa Monica clinic safe"},
    {"trip drugs", 2,   "Deliver the drug box to Trip at the pawnshop"},

    // Hunter Plus Quests
    {"hunter temple", 1,      "Clear the Chinatown temple of all threats"},
    {"hunter hallowbrook", 1, "Purge all evil forces inside Hallowbrook Hotel"},
    {"hunter giovanni", 1,    "Purge the Giovanni mansion and its crypts"},
    {"hunter bloodhunt", 1,   "Purge Santa Monica and exit via the underpass"},
    {"hunter society", 1,     "Arm the monastery's explosive trap (password: soc)"},
    {"hunter society", 2,     "Kill the attacking vampires and report to your leader"},

    // ======================== DOWNTOWN ========================
    // Plague (Fun With Pestilence)
    {"plague", 1,       "Speak with the Anarchs at the Last Round"},
    {"plague", 2,       "Visit Paul at Skyeline Apartments or question the bums"},
    {"plague", 3,       "Check Hannah's apartment in Skyeline (code: 1203)"},
    {"plague", 4,       "Track down Jezebel Locke at the Empire Arms Hotel"},
    {"plague", 5,       "Find Tin Can Bill in the alley across from Last Round"},
    {"plague", 6,       "Search the sewers near Tin Can Bill for the plaguebearer"},
    {"plague", 7,       "Continue hunting the plaguebearers"},
    {"plague", 8,       "Continue hunting the plaguebearers"},
    {"plague", 11,      "Report back to Damsel at the Last Round"},
    {"plague", 12,      "Report back to Damsel at the Last Round"},
    {"plague", 13,      "Report back to Damsel at the Last Round"},
    {"plague", 14,      "Show the strange flyer to Damsel at the Last Round"},
    {"plague", 15,      "Investigate the Downtown epidemic"},

    // AllPlague (More Fun With Pestilence)
    {"allplague", 1,    "Hunt down the remaining plaguebearers"},
    {"allplague", 2,    "Find the Downtown building bearing the flyer's symbol"},
    {"allplague", 3,    "Report Bishop Vick's death to Damsel"},
    {"allplague", 6,    "Visit Paul at Skyeline Apartments"},
    {"allplague", 7,    "Question the homeless around Downtown"},
    {"allplague", 8,    "Check Hannah's apartment in Skyeline (code: 1203)"},
    {"allplague", 9,    "Track down Jezebel Locke at the Empire Arms Hotel"},
    {"allplague", 10,   "Find Tin Can Bill in the alley across from Last Round"},
    {"allplague", 11,   "Search the sewers near Tin Can Bill for the plaguebearer"},
    {"allplague", 12,   "Show the strange flyer to Damsel at the Last Round"},
    {"allplague", 13,   "Report back to Damsel at the Last Round"},

    // Traffik (Traffik)
    {"traffik", 1,      "Steal the briefcase from the parking garage"},
    {"traffik", 2,      "Deliver the briefcase to Fat Larry"},

    // Confession (A Confession)
    {"confession", 1,   "Speak with the owner of Club Confession"},
    {"confession", 2,   "Deal with the Russians behind the Empire Arms Hotel"},
    {"confession", 3,   "Return to Venus Dare at Club Confession"},
    {"confession", 4,   "Return to Venus Dare at Club Confession"},

    // Venus (And Her Name Was Venus)
    {"venus", 1,        "Confront Boris in the Empire Arms Hotel penthouse"},
    {"venus", 2,        "Return to Venus Dare at Club Confession"},
    {"venus", 3,        "Return to Venus Dare at Club Confession"},

    // Kill Venus (Venucide)
    {"kill venus", 1,   "Kill Venus Dare at Club Confession"},
    {"kill venus", 2,   "Return to Boris in the Empire Arms penthouse"},

    // Junky (Attention Whore)
    {"junky", 1,        "Deal with Patty at Club Confession for Skelter"},
    {"junky", 2,        "Report back to Skelter at the Last Round"},
    {"junky", 5,        "Report back to Skelter at the Last Round"},
    {"junky", 6,        "Report back to Skelter at the Last Round"},
    {"junky", 7,        "Meet Patty in the back alley"},

    // Necromantic (Necromantic)
    {"necromantic", 1,  "Lure the TV reporter down to Pisha's lair"},
    {"necromantic", 2,  "Track down Milligan at Skyeline Apartments"},
    {"necromantic", 3,  "Report back to Pisha at the abandoned hospital"},

    // Occult (Occultish Personality)
    {"occult", 1,       "Find the museum fetish and Giovanni book for Pisha"},
    {"occult", 2,       "Retrieve the occult book from the Giovanni mansion"},
    {"occult", 3,       "Retrieve the occult fetish from the museum"},
    {"occult", 4,       "Bring both occult items back to Pisha"},

    // Regent (A Plague For The Angels)
    {"regent", 1,       "Speak with the Anarchs at the Last Round"},
    {"regent", 2,       "Track down the plaguebearer"},
    {"regent", 3,       "Report back to Regent Strauss"},
    {"regent", 4,       "Destroy all of the plaguebearers"},
    {"regent", 5,       "Report back to Regent Strauss"},
    {"regent", 8,       "Investigate the cause of the LA epidemic"},

    // Tutorial (Jyhad For Beginners)
    {"tutorial", 3,     "Feed on the mortal around the corner and return to Jack"},
    {"tutorial", 4,     "Head inside the building and meet Jack upstairs"},
    {"tutorial", 5,     "Find a way into the office to escape"},
    {"tutorial", 6,     "Find a key to the locked door"},
    {"tutorial", 7,     "Go outside and meet Jack around back"},
    {"tutorial", 8,     "Feed on the bum at the bottom of the stairs"},
    {"tutorial", 9,     "Feed on the rats nearby"},
    {"tutorial", 10,    "Sneak past the Sabbat guard through the double doors"},
    {"tutorial", 11,    "Kill the Sabbat member outside"},
    {"tutorial", 12,    "Head downstairs and move through the building"},
    {"tutorial", 13,    "Make your way past the Sabbat inside"},
    {"tutorial", 14,    "Ride the elevator up and defeat the gang"},

    // Dane (Elizabethan Rendezvous)
    {"dane", 1,         "Take the Santa Monica boat to investigate the Elizabeth Dane"},
    {"dane", 2,         "Report your findings to Prince LaCroix"},
    {"dane", 4,         "Speak with Nines Rodriguez at the Last Round"},
    {"dane", 5,         "Report back to Prince LaCroix"},
    {"dane", 6,         "Tell Prince LaCroix when you are ready to depart"},

    // Grout (Calling Dr. Grout)
    {"grout", 1,        "Travel to Alistair Grout's mansion"},
    {"grout", 2,        "Report Grout's demise to Prince LaCroix"},
    {"grout", 4,        "Escape Grout's mansion and report to Prince LaCroix"},
    {"grout", 5,        "Search Grout's mansion for Alistair Grout"},

    // Museum (Patron Of The Ancient Arts)
    {"museum", 1,       "Retrieve the Ankaran Sarcophagus from the museum"},
    {"museum", 2,       "Report the stolen sarcophagus to Prince LaCroix"},
    {"museum", 4,       "Enter storage (code: 2358) and recover the sarcophagus"},

    // Sarcophagus (The Epic Of The Ankaran Sarcophagus)
    {"sarcophagus", 1,  "Speak with Baron Isaac Abrams in Hollywood"},
    {"sarcophagus", 2,  "Locate the Ankaran Sarcophagus for Prince LaCroix"},
    {"sarcophagus", 3,  "Travel to the Giovanni mansion for the sarcophagus"},

    // Johansen (Society For The Preservation Of Professors)
    {"johansen", 1,     "Infiltrate the Society of Leopold and find Prof. Johansen"},
    {"johansen", 2,     "Report what you learned about the key to Prince LaCroix"},
    {"johansen", 3,     "Report what you learned about the key to Prince LaCroix"},

    // Shangrila (Hell At The Hallowbrook Hotel)
    {"shangrila", 1,    "Kill the Sabbat leader at Hallowbrook Hotel"},
    {"shangrila", 2,    "Confront the Sabbat leader in his lair"},
    {"shangrila", 3,    "Report back to Prince LaCroix"},
    {"shangrila", 5,    "Return to Prince LaCroix and report"},

    // Alliance (The Enemy Of My Enemy)
    {"alliance", 1,     "Ask at the Last Round where Nines is hiding"},
    {"alliance", 2,     "Find Nines Rodriguez in Griffith Park"},
    {"alliance", 3,     "Survive the ambush in Griffith Park"},

    // Ash (Ash To Ashes)
    {"ash", 1,          "Rescue Ash from the Society of Leopold"},
    {"ash", 4,          "Rescue Ash from the Society of Leopold"},

    // Library (Night At The Library)
    {"library", 1,      "Meet Beckett's friend Scott at the Santa Monica Smoke Shop"},
    {"library", 2,      "Investigate the end of Santa Monica Pier"},
    {"library", 3,      "Investigate the Santa Monica Coffee Shop"},
    {"library", 4,      "Enter the Downtown Public Library via the sewers"},
    {"library", 5,      "Search the Downtown Public Library for the Sabbat"},
    {"library", 6,      "Find the secret entrance opened by the hidden switch"},
    {"library", 7,      "Investigate the ritual chamber beneath the library"},

    // ======================== HOLLYWOOD ========================
    // Courier (Dead Ex)
    {"courier", 1,      "Check Ground 0's computer (josefk / kafka)"},
    {"courier", 2,      "Meet Isaac's contact behind the Fast Buck"},
    {"courier", 3,      "Find out what \"Ginger Swans\" refers to"},
    {"courier", 4,      "Search Ginger Swan's tomb in the Hollywood cemetery"},
    {"courier", 5,      "Bring the tape back to Isaac Abrams"},

    // Gargoyle (Gargoyle Removal Service)
    {"gargoyle", 1,     "Deal with the Gargoyle in the old Asian Theater"},
    {"gargoyle", 2,     "Report back to Isaac Abrams"},
    {"gargoyle", 3,     "Report back to Isaac Abrams"},
    {"gargoyle", 4,     "Ask Regent Strauss about the Gargoyle"},
    {"gargoyle", 6,     "Report back to Isaac Abrams"},
    {"gargoyle", 7,     "Inform Regent Strauss about the Gargoyle"},
    {"gargoyle", 9,     "Inform Isaac Abrams about the Gargoyle"},

    // Strip (Hot Stripper Assassin Action!)
    {"strip", 1,        "Eliminate the hunter Chastity at the Sin Bin"},
    {"strip", 2,        "Report back to VV at Vesuvius"},

    // Writer (B-Rated Writer)
    {"writer", 1,       "Get the script and collaborator's name from David Hatter"},
    {"writer", 2,       "Find Julius on the Santa Monica beach"},
    {"writer", 5,       "Report back to VV at Vesuvius"},
    {"writer", 8,       "Get the collaborator's name from David Hatter"},
    {"writer", 9,       "Report back to VV at Vesuvius"},

    // Hunters (Hunters Hunting)
    {"hunters", 1,      "Lead Ash safely through the Hollywood sewers"},
    {"hunters", 2,      "Convince a look-alike to switch clothes with Ash"},

    // Romero (You Only Die Once A Night)
    {"romero", 1,       "Defend the cemetery gates from the zombies"},

    // Tommy (A Dish Best Served Cold)
    {"tommy", 1,        "Convince Tommy Flayton to pan the Cavoletti Cafe"},
    {"tommy", 2,        "Check your haven email for LaCroix's reply"},

    // Imalia (Model Citizen)
    {"imalia", 1,       "Plant three cameras in Tawni Sessions' apartment"},
    {"imalia", 2,       "Activate the cameras on Tawni's PC (password: cleopatra)"},
    {"imalia", 3,       "Report back to Imalia in the warrens"},
    {"imalia", 4,       "Report back to Imalia in the warrens"},

    // Guy (Cover Girl)
    {"guy", 1,          "Find a copy of Guy magazine for Imalia"},
    {"guy", 2,          "Deliver Guy magazine to Imalia"},

    // Mitnick (A Tangled Web)
    {"mitnick", 1,      "Check your haven email for Mitnick's instructions"},
    {"mitnick", 2,      "Activate the Santa Monica hub at Megahurtz Computing"},
    {"mitnick", 3,      "Wait for Mitnick's next email at your haven"},
    {"mitnick", 4,      "Plant the camera and activate the Nocturne Theatre hub"},
    {"mitnick", 5,      "Wait for Mitnick's next email at your haven"},
    {"mitnick", 6,      "Activate the Hollywood hub at Metalhead Industries"},
    {"mitnick", 7,      "Wait for Mitnick's next email at your haven"},
    {"mitnick", 8,      "Activate the Chinatown hub at Kamikazi Zen"},

    // Loser (Pimpin' For Romero)
    {"loser", 1,        "Find a prostitute in Hollywood for Romero"},
    {"loser", 2,        "Lead the prostitute back to Romero's shack"},

    // Tape (Snuff Is Enough)
    {"tape", 1,         "Ask Hollywood smut peddlers about the snuff film"},
    {"tape", 2,         "Answer the payphone by the Red Spot"},
    {"tape", 3,         "Answer the payphone by the Red Spot"},
    {"tape", 4,         "Bring the complete snuff film to Isaac Abrams"},
    {"tape", 6,         "Check Room 2 at the Hollywood Luckee Star motel"},
    {"tape", 7,         "Use the key to investigate the Internet cafe"},

    // Kings Way (Going The Way Of Kings)
    {"kings way", 1,    "Investigate 609 King's Way in the Hollywood Hills"},
    {"kings way", 2,    "Follow the sewers beneath King's Way to the Nosferatu"},
    {"kings way", 3,    "Collect Isaac's gift"},
    {"kings way", 4,    "Return to the sewers to find the Nosferatu"},

    // Barabus (I Spy Barabus)
    {"barabus", 1,      "Speak with Ming-Xiao at Chinatown's Golden Temple"},
    {"barabus", 2,      "Answer the payphone outside the Fu Syndicate"},
    {"barabus", 4,      "Speak with Wong Ho at the Red Dragon restaurant"},

    // Gary (Poster Session)
    {"gary", 1,         "Mail Tap Hotel to Gary from your haven mailbox"},
    {"gary", 2,         "Mail the Haunted LA photo to Gary"},
    {"gary", 3,         "Mail the Jock Shot tape to Gary"},
    {"gary", 4,         "Mail the wooden pull toy to Gary"},
    {"gary", 5,         "Mail the transponder name plate to Gary"},
    {"gary", 6,         "Mail a throwing star to Gary"},
    {"gary", 7,         "Mail the squashed Odious Chalice to Gary"},
    {"gary", 8,         "Mail the Tzimisce ball to Gary"},

    // ======================== CHINATOWN ========================
    // Kiki (Kikinapped)
    {"kiki", 1,         "Rescue Wong Ho's daughter Kiki from the Lotus Blossom"},
    {"kiki", 2,         "Return to Wong Ho at the Red Dragon"},

    // Gangster (Original Gangster)
    {"gangster", 1,     "Meet Zhao at his Chinatown warehouse"},
    {"gangster", 2,     "Head to the Glaze nightclub to see Johnny"},

    // Johnny (Dragon's Tail)
    {"johnny", 1,       "Reach Johnny's office upstairs at Glaze (password: 725)"},
    {"johnny", 2,       "Kill Johnny for the Mandarin"},

    // Mandarin (Come Into My Parlor)
    {"mandarin", 1,     "Meet the Mandarin at the Fu Syndicate"},
    {"mandarin", 2,     "Confront the Mandarin in the Fu Syndicate"},
    {"mandarin", 3,     "Find and free Barabus inside the Fu Syndicate"},

    // Yukie (Gone Fishin')
    {"yukie", 1,        "Ask around Chinatown about the hengeyokai demon"},
    {"yukie", 2,        "Look for Zygaena at the Red Dragon restaurant"},
    {"yukie", 3,        "Tell Yukie about the fish market meeting"},
    {"yukie", 4,        "Meet Yukie and Zygaena at the fish market"},
    {"yukie", 8,        "Report back to Yukie"},

    // Eyes (Eye Gouge Hell)
    {"eyes", 1,         "Harvest Lin's eyes from the noodle shop freezer"},
    {"eyes", 2,         "Return Lin's eyes to the White Cloud vendor"},

    // Ox (Bad Luck Farmer)
    {"ox", 1,           "Place the talisman in the marked Lotus Blossom locker"},
    {"ox", 2,           "Report back to the White Cloud vendor"},
    {"ox", 3,           "Report back to the White Cloud vendor"},
    {"ox", 7,           "Return to the White Cloud vendor"},

    // Hitman (The Hitman Impasse)
    {"hitman", 1,       "Eliminate Lu Fang for Ji Wen Ja"},
    {"hitman", 2,       "Eliminate Ji Wen Ja for Lu Fang"},
    {"hitman", 3,       "Return to Ji Wen Ja"},
    {"hitman", 4,       "Return to Lu Fang"},
    {"hitman", 5,       "Return to Ji Wen Ja later for your payment"},
    {"hitman", 6,       "Return to Lu Fang later for your payment"},
    {"hitman", 10,      "Inform the other hitman of the truce"},

    // Giovanni (Italian Dinner)
    {"giovanni", 1,     "Infiltrate the Giovanni mansion for the sarcophagus"},
    {"giovanni", 2,     "Locate the sarcophagus inside the Giovanni mansion"},
    {"giovanni", 3,     "Secure the Ankaran Sarcophagus"},
    {"giovanni", 5,     "Deliver the Ankaran Sarcophagus to Prince LaCroix"},

    // Dirt (Dirty Dishes)
    {"dirt", 1,         "Help one of the Giovanni candidates"},

    // Prince (Royal Flush)
    {"prince", 1,       "Deliver the sarcophagus key to Prince LaCroix"},
    {"prince", 2,       "Deliver the key and confront Prince LaCroix"},
    {"prince", 3,       "Confront and finish Prince LaCroix"},
};

std::string to_lower_ascii(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string make_override_key(const std::string& title, int stage_id) {
    return to_lower_ascii(trim_ws(title)) + "#" + std::to_string(stage_id);
}

} // namespace

const char* lookup_builtin_quest_objective(const std::string& quest_title, int stage_id) {
    if (quest_title.empty() || stage_id <= 0) return nullptr;
    const std::string low = to_lower_ascii(trim_ws(quest_title));
    for (const auto& entry : kBuiltinObjectives) {
        if (entry.stage == stage_id && low == entry.quest) {
            return entry.text;
        }
    }
    return nullptr;
}

void parse_quest_objectives_override(const char* text,
                                     std::unordered_map<std::string, std::string>& out_map) {
    if (!text) return;
    const char* p = text;
    while (*p) {
        const char* nl = std::strchr(p, '\n');
        std::string line = nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p);
        p = nl ? (nl + 1) : (p + std::strlen(p));
        line = trim_ws(line);
        if (line.empty() || line[0] == '#' || (line.size() >= 2 && line[0] == '/' && line[1] == '/')) continue;
        const size_t p1 = line.find('|');
        if (p1 == std::string::npos) continue;
        const size_t p2 = line.find('|', p1 + 1);
        if (p2 == std::string::npos) continue;
        const std::string qtitle = trim_ws(line.substr(0, p1));
        const int st_id = std::atoi(trim_ws(line.substr(p1 + 1, p2 - p1 - 1)).c_str());
        const std::string obj = trim_ws(line.substr(p2 + 1));
        if (!qtitle.empty() && st_id > 0 && !obj.empty()) {
            out_map[make_override_key(qtitle, st_id)] = obj;
        }
    }
}

std::string condense_quest_objective(const std::string& raw_desc) {
    if (raw_desc.empty()) return {};

    // 1. Collapse newlines/tabs and drop long quoted blocks (e.g. poems/riddles > 28 chars).
    std::string clean;
    clean.reserve(raw_desc.size());
    for (size_t i = 0; i < raw_desc.size(); ++i) {
        const char c = raw_desc[i];
        if (c == '"') {
            const size_t end_q = raw_desc.find('"', i + 1);
            if (end_q != std::string::npos && (end_q - i) > 28) {
                i = end_q;
                continue;
            }
        }
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!clean.empty() && clean.back() != ' ') clean.push_back(' ');
        } else {
            clean.push_back(c);
        }
    }
    clean = trim_ws(clean);
    if (clean.empty()) return {};

    // 2. Split into sentences.
    std::vector<std::string> sentences;
    size_t start = 0;
    for (size_t i = 0; i < clean.size(); ++i) {
        const char c = clean[i];
        const bool end_punct = (c == '.' || c == '!' || c == '?');
        const bool next_sep = (i + 1 >= clean.size() || std::isspace(static_cast<unsigned char>(clean[i + 1])));
        // Don't split on honorifics like "Mr." / "Dr." / "M." / "St." / "Prof."
        if (end_punct && next_sep) {
            std::string seg = trim_ws(clean.substr(start, i - start + 1));
            std::string low = to_lower_ascii(seg);
            bool abbrev = false;
            for (const char* ab : {"mr.", "mrs.", "ms.", "dr.", "prof.", "st.", "m."}) {
                const size_t al = std::strlen(ab);
                if (low.size() >= al && low.compare(low.size() - al, al, ab) == 0 &&
                    (low.size() == al || std::isspace(static_cast<unsigned char>(low[low.size() - al - 1])))) {
                    abbrev = true;
                    break;
                }
            }
            if (!abbrev) {
                if (!seg.empty()) sentences.push_back(std::move(seg));
                start = i + 1;
            }
        }
    }
    if (start < clean.size()) {
        std::string tail = trim_ws(clean.substr(start));
        if (!tail.empty()) sentences.push_back(std::move(tail));
    }
    if (sentences.empty()) sentences.push_back(clean);

    // 3. Score sentences to find the most actionable directive (preferring later actionable sentences).
    static const char* const kActionCues[] = {
        "you need to ", "you must ", "you should ", "you are to ", "you'll need to ",
        "you have to ", "wants you to ", "asked you to ", "told you to ", "suggested you ",
        "has asked you to ", "has sent you to ", "sent you to ", "bidden you to ",
        "report back to ", "return to ", "go back to ", "go to ", "head to ",
        "speak with ", "talk to ", "meet with ", "find ", "locate ", "retrieve ",
        "deliver ", "bring ", "kill ", "destroy ", "eliminate ", "rescue ",
        "investigate ", "search ", "enter ", "infiltrate ", "activate ", "time to "
    };

    int best_idx = 0;
    int best_score = -1;
    for (int i = 0; i < static_cast<int>(sentences.size()); ++i) {
        const std::string low = to_lower_ascii(sentences[static_cast<size_t>(i)]);
        int score = 0;
        for (const char* cue : kActionCues) {
            if (low.find(cue) != std::string::npos) score += 10;
        }
        // Mild preference for concise sentences and the concluding directive sentence
        if (low.size() <= 90) score += 2;
        if (i == static_cast<int>(sentences.size()) - 1 && score > 0) score += 3;
        if (score > best_score) {
            best_score = score;
            best_idx = i;
        }
    }

    std::string chosen = sentences[static_cast<size_t>(best_idx)];

    // 4. Convert narrative framing ("X wants you to Y" / "You need to Y") into imperative ("Y").
    static const char* const kLeadStrips[] = {
        "has asked you to ", "wants you to ", "asked you to ", "told you to ",
        "has sent you to ", "sent you to ", "has bidden you to ", "bidden you to ",
        "has given you the task of ", "has suggested you ", "suggested you ",
        "perhaps you should ", "perhaps you need to ", "you should probably ",
        "you'd best ", "you'll need to ", "you still need to ", "you need to ",
        "you must ", "you should ", "you are to ", "you have to ",
        "now you must ", "now you need to ", "time to ", "better "
    };
    const std::string low_ch = to_lower_ascii(chosen);
    for (const char* lead : kLeadStrips) {
        const size_t pos = low_ch.find(lead);
        if (pos != std::string::npos && pos < 64) {
            std::string rest = trim_ws(chosen.substr(pos + std::strlen(lead)));
            if (rest.size() >= 8) {
                chosen = std::move(rest);
                break;
            }
        }
    }

    // 5. Trim trailing period/colon and secondary subordinate clauses if still long.
    while (!chosen.empty() && (chosen.back() == '.' || chosen.back() == ':' || chosen.back() == ' ')) {
        chosen.pop_back();
    }
    constexpr size_t kMaxLen = 74;
    if (chosen.size() > kMaxLen) {
        const std::string lc = to_lower_ascii(chosen);
        for (const char* cut : {", which ", ", who ", ", where ", ", as ", ", because ", " - ", "; "}) {
            const size_t pos = lc.find(cut);
            if (pos != std::string::npos && pos >= 20 && pos <= kMaxLen) {
                chosen.resize(pos);
                break;
            }
        }
    }
    if (chosen.size() > kMaxLen) {
        size_t sp = chosen.rfind(' ', kMaxLen - 3);
        if (sp == std::string::npos || sp < 24) sp = kMaxLen - 3;
        chosen.resize(sp);
        while (!chosen.empty() && (chosen.back() == ',' || chosen.back() == ';' || chosen.back() == ' ')) {
            chosen.pop_back();
        }
        chosen += "...";
    }
    if (!chosen.empty()) {
        chosen[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(chosen[0])));
    }
    return chosen;
}

std::string resolve_short_quest_objective(
    const std::string& quest_title,
    int stage_id,
    const std::string& fallback_desc,
    const std::unordered_map<std::string, std::string>* overrides) {
    if (overrides && !overrides->empty() && !quest_title.empty() && stage_id > 0) {
        const auto it = overrides->find(make_override_key(quest_title, stage_id));
        if (it != overrides->end() && !it->second.empty()) {
            return it->second;
        }
    }
    if (const char* builtin = lookup_builtin_quest_objective(quest_title, stage_id)) {
        return std::string(builtin);
    }
    return condense_quest_objective(fallback_desc);
}

} // namespace giltui
