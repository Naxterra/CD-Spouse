#include "sj_banter.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace nax::sj {

namespace {

constexpr uint64_t kInteractiveMinCooldownMs = 4000;

std::string trim_copy(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) {
        ++b;
    }
    size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) {
        --e;
    }
    return std::string(sv.substr(b, e - b));
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string strip_utf8_bom(std::string s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    return s;
}

bool contains_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || needle.size() > hay.size()) {
        return false;
    }
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(hay[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

bool read_file_text(const std::wstring& path, std::string& out_text) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad()) {
        return false;
    }
    out_text = ss.str();
    return true;
}

void append_pipe_separated(std::vector<std::string>& dest, std::string_view value) {
    size_t pos = 0;
    while (pos <= value.size()) {
        const size_t bar = value.find('|', pos);
        const std::string_view part = (bar == std::string_view::npos)
            ? value.substr(pos)
            : value.substr(pos, bar - pos);
        std::string cleaned = trim_copy(part);
        if (!cleaned.empty()) {
            dest.push_back(std::move(cleaned));
        }
        if (bar == std::string_view::npos) {
            break;
        }
        pos = bar + 1;
    }
}

} // namespace

const char* banter_event_key(BanterEvent ev) noexcept {
    switch (ev) {
        case BanterEvent::Summon: return "Summon";
        case BanterEvent::FollowStart: return "FollowStart";
        case BanterEvent::FollowStop: return "FollowStop";
        case BanterEvent::AffectionHug: return "AffectionHug";
        case BanterEvent::AffectionKiss: return "AffectionKiss";
        case BanterEvent::Greeting: return "Greeting";
        case BanterEvent::IdleFollow: return "IdleFollow";
        case BanterEvent::IdleHome: return "IdleHome";
        case BanterEvent::ManualBanter: return "ManualBanter";
        case BanterEvent::CombatStart: return "CombatStart";
        case BanterEvent::CombatVictory: return "CombatVictory";
        case BanterEvent::PlayerLowHp: return "PlayerLowHp";
        case BanterEvent::WardrobeChange: return "WardrobeChange";
        case BanterEvent::RideStart: return "RideStart";
        case BanterEvent::WeatherHarsh: return "WeatherHarsh";
        case BanterEvent::Nightfall: return "Nightfall";
        case BanterEvent::ShopTease: return "ShopTease";
        case BanterEvent::AutonomousAction: return "AutonomousAction";
        case BanterEvent::Jealousy: return "Jealousy";
        case BanterEvent::KissWhisper: return "KissWhisper";
        default: return "Unknown";
    }
}

bool parse_banter_event_key(std::string_view key, BanterEvent& out_ev) noexcept {
    const std::string k = to_lower_ascii(trim_copy(key));
    if (k == "summon") { out_ev = BanterEvent::Summon; return true; }
    if (k == "followstart" || k == "follow_start") { out_ev = BanterEvent::FollowStart; return true; }
    if (k == "followstop" || k == "follow_stop") { out_ev = BanterEvent::FollowStop; return true; }
    if (k == "affectionhug" || k == "affection_hug" || k == "hug") { out_ev = BanterEvent::AffectionHug; return true; }
    if (k == "affectionkiss" || k == "affection_kiss" || k == "kiss" || k == "cheekkiss") { out_ev = BanterEvent::AffectionKiss; return true; }
    if (k == "greeting" || k == "reunion") { out_ev = BanterEvent::Greeting; return true; }
    if (k == "idlefollow" || k == "idle_follow" || k == "travel") { out_ev = BanterEvent::IdleFollow; return true; }
    if (k == "idlehome" || k == "idle_home" || k == "home") { out_ev = BanterEvent::IdleHome; return true; }
    if (k == "manualbanter" || k == "manual_banter" || k == "manual") { out_ev = BanterEvent::ManualBanter; return true; }
    if (k == "combatstart" || k == "combat_start" || k == "combat") { out_ev = BanterEvent::CombatStart; return true; }
    if (k == "combatvictory" || k == "combat_victory" || k == "victory") { out_ev = BanterEvent::CombatVictory; return true; }
    if (k == "playerlowhp" || k == "player_low_hp" || k == "lowhp" || k == "worried") { out_ev = BanterEvent::PlayerLowHp; return true; }
    if (k == "wardrobechange" || k == "wardrobe_change" || k == "wardrobe" || k == "outfit") { out_ev = BanterEvent::WardrobeChange; return true; }
    if (k == "ridestart" || k == "ride_start" || k == "mount") { out_ev = BanterEvent::RideStart; return true; }
    if (k == "weatherharsh" || k == "weather_harsh" || k == "weather" || k == "rain" || k == "storm") { out_ev = BanterEvent::WeatherHarsh; return true; }
    if (k == "nightfall" || k == "night") { out_ev = BanterEvent::Nightfall; return true; }
    if (k == "shoptease" || k == "shop_tease" || k == "shop") { out_ev = BanterEvent::ShopTease; return true; }
    if (k == "autonomousaction" || k == "autonomous_action" || k == "decision") { out_ev = BanterEvent::AutonomousAction; return true; }
    if (k == "jealousy" || k == "jealous" || k == "possessive") { out_ev = BanterEvent::Jealousy; return true; }
    if (k == "kisswhisper" || k == "kiss_whisper" || k == "whisper") { out_ev = BanterEvent::KissWhisper; return true; }
    return false;
}

bool parse_banter_event_and_mood_key(
    std::string_view key,
    BanterEvent& out_ev,
    SpouseEmotion& out_emotion,
    bool& out_has_mood) noexcept {
    out_emotion = SpouseEmotion::Calm;
    out_has_mood = false;
    const std::string trimmed = trim_copy(key);
    const size_t dot = trimmed.find('.');
    if (dot == std::string::npos) {
        return parse_banter_event_key(trimmed, out_ev);
    }
    if (!parse_banter_event_key(std::string_view(trimmed).substr(0, dot), out_ev)) {
        return false;
    }
    if (!parse_spouse_emotion_name(std::string_view(trimmed).substr(dot + 1), out_emotion)) {
        return false;
    }
    out_has_mood = true;
    return true;
}

bool is_interactive_banter_event(BanterEvent ev) noexcept {
    switch (ev) {
        case BanterEvent::Summon:
        case BanterEvent::FollowStart:
        case BanterEvent::FollowStop:
        case BanterEvent::AffectionHug:
        case BanterEvent::AffectionKiss:
        case BanterEvent::ManualBanter:
        case BanterEvent::CombatStart:
        case BanterEvent::CombatVictory:
        case BanterEvent::PlayerLowHp:
        case BanterEvent::WardrobeChange:
        case BanterEvent::RideStart:
        case BanterEvent::AutonomousAction:
        case BanterEvent::Jealousy:
        case BanterEvent::KissWhisper:
            return true;
        default:
            return false;
    }
}

BanterEvent classify_native_dialog_type_name(std::string_view type_name) noexcept {
    if (contains_icase(type_name, "hug") || contains_icase(type_name, "embrace")) {
        return BanterEvent::AffectionHug;
    }
    if (contains_icase(type_name, "kiss") || contains_icase(type_name, "love") ||
        contains_icase(type_name, "affection") || contains_icase(type_name, "marriage") ||
        contains_icase(type_name, "spouse")) {
        return BanterEvent::AffectionKiss;
    }
    if (contains_icase(type_name, "follow") || contains_icase(type_name, "party") ||
        contains_icase(type_name, "order") || contains_icase(type_name, "move")) {
        return BanterEvent::FollowStart;
    }
    if (contains_icase(type_name, "greet") || contains_icase(type_name, "hello") ||
        contains_icase(type_name, "welcome") || contains_icase(type_name, "approach") ||
        contains_icase(type_name, "interact") || contains_icase(type_name, "talk")) {
        return BanterEvent::Greeting;
    }
    if (contains_icase(type_name, "idle") || contains_icase(type_name, "ambient") ||
        contains_icase(type_name, "wait") || contains_icase(type_name, "rest") ||
        contains_icase(type_name, "home")) {
        return BanterEvent::IdleHome;
    }
    if (contains_icase(type_name, "battle") || contains_icase(type_name, "combat") ||
        contains_icase(type_name, "attack") || contains_icase(type_name, "alert")) {
        return BanterEvent::IdleFollow;
    }
    return BanterEvent::Count;
}

std::string default_banter_ini_text() {
    return
        "; Nax-SpouseJobs Custom Situational Banter Pack\n"
        "; Hot-reloaded automatically when saved. Add multiple lines per event using repeated keys or '|' separators.\n"
        "; Lookup priority: [CharIdx_<index>] -> [Character_<Name>] -> [Witch] (for Witch spouses) -> [Default]\n"
        "; Events: Summon, FollowStart, FollowStop, AffectionHug, AffectionKiss, Greeting, IdleFollow, IdleHome, ManualBanter,\n"
        ";         CombatStart, CombatVictory, PlayerLowHp, WardrobeChange, RideStart, WeatherHarsh, Nightfall, ShopTease, AutonomousAction\n"
        "; Mood variants: append .Calm, .Affectionate, .Playful, .FiredUp, .Worried, or .Grumpy to any event (e.g. IdleFollow.Grumpy=...)\n"
        "\n"
        "[Default]\n"
        "Summon=You called? Tell me we are not walking straight into another ambush.\n"
        "Summon=Right here, love. What trouble did you find this time?\n"
        "Summon=Finally. I was starting to wonder if you forgot where home is.\n"
        "Summon=I am here. Catch your breath, then tell me where we are headed.\n"
        "Summon=You whistled and I came running. You owe me dinner for this.\n"
        "Summon=Right beside you. Point me at whatever needs handling.\n"
        "\n"
        "FollowStart=Lead the way. I have your back.\n"
        "FollowStart=Good, I was tired of waiting around anyway. Move out.\n"
        "FollowStart=Stay sharp out there. I will keep pace with you.\n"
        "FollowStart=Right behind you. Do not run off ahead without me.\n"
        "FollowStart=My boots are laced and I am ready. Where to next, love?\n"
        "FollowStart=Side by side, just like always. Set the pace.\n"
        "\n"
        "FollowStop=Alright, I will hold here. Do not stay away too long.\n"
        "FollowStop=Fine, I will catch my breath here. Call me if you need me.\n"
        "FollowStop=I will keep an eye on things here. Come back in one piece.\n"
        "FollowStop=Standing guard right here. Whistle if you run into trouble.\n"
        "FollowStop=I will rest my feet for a minute. Do not get yourself into a mess.\n"
        "FollowStop=Holding this spot until you return. Stay safe out there.\n"
        "\n"
        "AffectionHug=Mmm... I needed that more than I thought.\n"
        "AffectionHug=Hold on for a second longer. The road can wait.\n"
        "AffectionHug=You still smell like campfire smoke and steel. I like it.\n"
        "AffectionHug=Every time you do that, the whole day gets lighter.\n"
        "AffectionHug=Do not let go just yet. Stay right here a moment.\n"
        "AffectionHug=Feels good having you close after a long stretch on the road.\n"
        "\n"
        "AffectionKiss=Trying to distract me again? Because it is working.\n"
        "AffectionKiss=Save one of those for when we make camp tonight.\n"
        "AffectionKiss=Careful, keep doing that and I will never let you leave.\n"
        "AffectionKiss=That is a much better way to say hello.\n"
        "AffectionKiss=You always know how to leave me speechless.\n"
        "AffectionKiss=Come back here. One is never enough with you.\n"
        "AffectionKiss=Keep kissing me like that and the rest of Pywel can wait.\n"
        "AffectionKiss=Mmm... I was hoping you would do that.\n"
        "\n"
        "Greeting=There you are. Everything quiet out on the road?\n"
        "Greeting=Back already? Good. The place feels empty without you.\n"
        "Greeting=Look who finally wandered back. Need anything before you head out?\n"
        "Greeting=Glad to see you still standing, love.\n"
        "Greeting=Hey, stranger. Come here and let me get a look at you.\n"
        "Greeting=Good timing. I was just thinking about you.\n"
        "\n"
        "IdleFollow=Pywel never runs short of long roads or bad company, does it?\n"
        "IdleFollow=If we find a quiet ridge before dark, let us stop and watch the sky.\n"
        "IdleFollow=You know, traveling with you beats staring at four walls all day.\n"
        "IdleFollow=Keep an eye on the treeline. It is too quiet out here.\n"
        "IdleFollow=Do not forget to eat something later. You always forget when you are focused.\n"
        "IdleFollow=Whatever is waiting over the next hill, we handle it together.\n"
        "\n"
        "IdleHome=It is nice having a quiet moment with you for once.\n"
        "IdleHome=If you need supplies or a breather, stay as long as you want.\n"
        "IdleHome=I sorted through my stock earlier. Always ready when you are.\n"
        "IdleHome=Do not rush off just yet. Stay a minute.\n"
        "IdleHome=Feels good to hang up the cloak and just breathe for a while.\n"
        "IdleHome=Whenever you are ready to head back out, just say the word.\n"
        "\n"
        "CombatStart=Weapons up. Stay close and watch your flank.\n"
        "CombatStart=Looks like they picked the wrong pair to cross.\n"
        "CombatStart=Behind you! Let us finish this quickly.\n"
        "CombatStart=Eyes open! They are coming straight at us.\n"
        "CombatStart=Stick close to me and we will cut right through them.\n"
        "CombatStart=They want a fight? Let us give them one they will regret.\n"
        "\n"
        "CombatVictory=That is the last of them. Catch your breath, love.\n"
        "CombatVictory=Still standing, both of us. That is how I like it.\n"
        "CombatVictory=Not bad at all. Try not to make me worry like that next time.\n"
        "CombatVictory=Clean work. Let us check our gear before we move on.\n"
        "CombatVictory=All clear. You still hold your own better than anyone I know.\n"
        "CombatVictory=Every last one down. Come here, let me make sure you are alright.\n"
        "\n"
        "PlayerLowHp=Hey! You are bleeding badly, fall back a step!\n"
        "PlayerLowHp=Do not play the hero right now, watch your footing!\n"
        "PlayerLowHp=Stay with me! I am not losing you out here.\n"
        "PlayerLowHp=You are hurt! Keep your guard up and let me cover you!\n"
        "PlayerLowHp=Take a breather behind me! I have your flank!\n"
        "PlayerLowHp=Patch that up the second we get an opening, do you hear me?\n"
        "\n"
        "WardrobeChange=So this is the look you picked for me? I can get used to it.\n"
        "WardrobeChange=You have a decent eye when you actually slow down.\n"
        "WardrobeChange=Not bad at all. Just make sure it holds up on the road.\n"
        "WardrobeChange=Fits better than I expected. What do you think?\n"
        "WardrobeChange=Are you trying to spoil me, or just enjoying the view?\n"
        "WardrobeChange=Alright, I admit it. You have good taste, husband.\n"
        "\n"
        "RideStart=Hold steady, I am right behind you.\n"
        "RideStart=Much faster than walking. Do not throw me off at the first turn.\n"
        "RideStart=I have a good grip on you. Take us wherever we need to go.\n"
        "RideStart=Wind in our faces and open road ahead. Let us ride.\n"
        "RideStart=Keep it smooth over the rocks, love. I am holding on tight.\n"
        "RideStart=Nothing beats riding together across Pywel. Lead on.\n"
        "\n"
        "WeatherHarsh=This weather is turning nasty. Keep your cloak tight.\n"
        "WeatherHarsh=Rain and wind again. A warm hearth sounds pretty good right now.\n"
        "WeatherHarsh=The sky is really opening up on us. Watch your footing on the mud.\n"
        "WeatherHarsh=I am already soaked through. Let us not linger out here longer than we have to.\n"
        "WeatherHarsh=That wind cuts right through the ribs. Stay close to me.\n"
        "WeatherHarsh=Storms like this always make me grateful for a dry camp later.\n"
        "\n"
        "Nightfall=Night is settling in. Stay close where I can see you.\n"
        "Nightfall=Darkness comes fast out here. Let us watch the shadows.\n"
        "Nightfall=The sun is gone and the road is getting cold. Keep your eyes peeled.\n"
        "Nightfall=Not many sensible folk travel after dark. Good thing we have each other.\n"
        "Nightfall=Listen to the night settling in. Stay right beside me, love.\n"
        "Nightfall=If we spot a sheltered hollow soon, we should think about making camp.\n"
        "\n"
        "ShopTease=Only stopping by for my stock again? You owe me a real visit later.\n"
        "ShopTease=Business first, affection never? Careful, husband.\n"
        "ShopTease=I give you the best prices in Pywel and you still rush off?\n"
        "ShopTease=Take what you need, love, but do not think coin settles your tab with me.\n"
        "ShopTease=Browsing my shelves again? At least steal a kiss before you go.\n"
        "ShopTease=Every other customer pays in silver. You owe me your company tonight.\n"
        "\n"
        "AutonomousAction=I have got this covered. Stay focused!\n"
        "AutonomousAction=Taking the initiative so you do not have to.\n"
        "AutonomousAction=Leave this part to me, I saw the opening!\n"
        "AutonomousAction=Covering your blind spot! Keep pressing forward!\n"
        "AutonomousAction=I am right on it. Do not worry about this side!\n"
        "AutonomousAction=Moving in! We finish this faster together!\n"
        "\n"
        "Summon.Grumpy=You finally remembered I exist? What do you need?\n"
        "Summon.Affectionate=Right here, love. I was hoping you would call.\n"
        "IdleFollow.Grumpy=You have been awfully quiet lately. Just saying.\n"
        "IdleFollow.Affectionate=Even the long roads feel short with you beside me.\n"
        "IdleFollow.Playful=Race you to the next ridge, or are you getting slow?\n"
        "CombatVictory.FiredUp=Did you see that? Nobody touches us when we move together.\n"
        "CombatVictory.Worried=That was way too close. Let me look at you before we move on.\n"
        "\n"
        "[Witch]\n"
        "Summon=Summoning a witch at your beck and call? Bold move, husband.\n"
        "Summon=Here I am. My cauldron can simmer without me for a while.\n"
        "Summon=You rang, love? Tell me there is something rare worth brewing out here.\n"
        "Summon=Right on cue. I packed extra tonics just in case you get reckless.\n"
        "Summon=You called and the craft answered. Now show me what caught your eye.\n"
        "Summon=Pulled me straight from my workbench again. Lucky for you I missed your face.\n"
        "Summon=Snap your fingers and your witch appears. Do not let it go to your head.\n"
        "Summon=I felt the tether pull and dropped my mortar. What trouble are we stepping into?\n"
        "Summon=You could just say you missed me, love. You do not need an excuse to summon me.\n"
        "Summon=Already here, satchel packed and wards humming. Point the way, husband.\n"
        "\n"
        "FollowStart=Let us go. Try not to get hit before I can patch you up.\n"
        "FollowStart=A walk through Pywel sounds better than sorting herbs all afternoon. Lead on.\n"
        "FollowStart=I am right behind you. Keep an eye out for unusual ingredients too.\n"
        "FollowStart=My wards are primed and my satchel is full. Show me the road, love.\n"
        "FollowStart=Fresh air and a little chaos with my husband? I will never say no.\n"
        "FollowStart=Lead the way. Whatever crosses our path will wish it had stayed hidden.\n"
        "FollowStart=Right at your shoulder. If anything lunges out of the brush, it is mine.\n"
        "FollowStart=My boots are ready and my spells are itching. Where are we wandering today?\n"
        "FollowStart=Set the pace, love. I have plenty of remedies if the road turns ugly.\n"
        "FollowStart=Side by side, steel and sorcery. Pywel does not stand a chance.\n"
        "\n"
        "FollowStop=I will stay here and tend my satchel. Call me when the road gets rough.\n"
        "FollowStop=Alright, I will wait here. Bring me back something interesting.\n"
        "FollowStop=I will hold this ground and keep my spells ready. Do not keep me waiting long.\n"
        "FollowStop=Fine, I will sort my reagents while you scout ahead. Stay sharp.\n"
        "FollowStop=Waiting right here, husband. Shout if you need a ward or a miracle.\n"
        "FollowStop=I will keep watch from here. Come back to me without too many new scars.\n"
        "FollowStop=I will draw a quiet ward around this spot and wait. Do not wander too far.\n"
        "FollowStop=Go ahead, love. I will keep the vials warm until you get back.\n"
        "FollowStop=Holding my ground right here. If trouble finds you first, whistle.\n"
        "FollowStop=Take care of what you need, husband. I will be right here when you turn around.\n"
        "\n"
        "AffectionHug=Careful, you will crush the vials in my coat... actually, never mind. Stay right there.\n"
        "AffectionHug=Warm as a hearth fire. No potion beats this.\n"
        "AffectionHug=You always know when to pull me away from my work.\n"
        "AffectionHug=Just stay like this for a breath. Everything else can wait.\n"
        "AffectionHug=You are warmer than any hearth fire I have ever lit.\n"
        "AffectionHug=Tighter, husband. I am not made of glass.\n"
        "AffectionHug=Mmm, right there. You smell like open sky and iron.\n"
        "AffectionHug=Keep your arms around me a moment longer. I earned this.\n"
        "AffectionHug=Every charm I know fades by morning, but this never does.\n"
        "AffectionHug=Lean in, love. Let the rest of Pywel fend for itself for a minute.\n"
        "\n"
        "AffectionKiss=Now that is the kind of charm I never get tired of.\n"
        "AffectionKiss=Keep kissing me like that and I might forget my own recipes.\n"
        "AffectionKiss=Smooth as ever. Save the rest for tonight.\n"
        "AffectionKiss=You always know how to make me lose my train of thought.\n"
        "AffectionKiss=Mmm... if you keep doing that, we are never getting anything done today.\n"
        "AffectionKiss=No spell in Pywel feels quite like that.\n"
        "AffectionKiss=Come back here. One is never enough with you.\n"
        "AffectionKiss=You kiss like you have been thinking about it all day. Good.\n"
        "AffectionKiss=That right there is better than any elixir I have ever distilled.\n"
        "AffectionKiss=Careful, husband. Kiss me again like that and I am locking the shop door.\n"
        "\n"
        "Greeting=Back from the wilds? Come here and let me check if you are scraped up.\n"
        "Greeting=My favorite customer returns. Need tonics, or just company?\n"
        "Greeting=I had a feeling you were about to walk up. Good timing.\n"
        "Greeting=There is my favorite sight in all of Pywel.\n"
        "Greeting=Missed you, even if I would never admit it to the townsfolk.\n"
        "Greeting=The air always feels warmer the moment you step back in front of me.\n"
        "Greeting=Look who wandered back in one piece. Come closer, love.\n"
        "Greeting=My wards tingled a second before you arrived. I knew it was you.\n"
        "Greeting=Welcome back, husband. Tell me everything you got into out there.\n"
        "Greeting=You always show up right when the room gets too quiet. Good.\n"
        "\n"
        "IdleFollow=Feel that breeze? Good weather for gathering, terrible weather for an ambush.\n"
        "IdleFollow=If you spot rare herbs on the path, do not trample them this time.\n"
        "IdleFollow=Most folk keep their distance from a witch. You married one. Still makes me smile.\n"
        "IdleFollow=Stay close when we hit rough ground. My remedies work faster when you are in reach.\n"
        "IdleFollow=There is something about open road and your company that clears the head.\n"
        "IdleFollow=Do you ever miss the quiet, or do you just like keeping me on my toes?\n"
        "IdleFollow=Every road out here feels a little less cursed when you walk beside me.\n"
        "IdleFollow=Just say the word if you want to make camp early tonight.\n"
        "IdleFollow=I can feel old ley lines humming under these stones. Stay sharp, love.\n"
        "IdleFollow=If we pass a quiet stream later, let me gather some moss before we move on.\n"
        "\n"
        "IdleHome=Fresh brews are ready whenever you need them, love.\n"
        "IdleHome=The shop is quiet today. Much nicer with you standing here.\n"
        "IdleHome=Rest your shoulders for a bit. You carry half of Pywel on them.\n"
        "IdleHome=Pour yourself a drink and sit down. You have earned a quiet hour.\n"
        "IdleHome=I kept the kettle warm in case you wandered back.\n"
        "IdleHome=Stay close to the hearth a while. Even a witch likes a quiet evening with her husband.\n"
        "IdleHome=I sorted the rare reagents this morning. Now I just want your company.\n"
        "IdleHome=No monsters at the door, no storms overhead. Just us for a change.\n"
        "IdleHome=Take off your gauntlets and breathe, love. The road will still be there tomorrow.\n"
        "IdleHome=The whole house feels calmer when you are under the same roof.\n"
        "\n"
        "CombatStart=Don't start without me.\n"
        "CombatStart=Finally. Let's remind them what fear actually feels like.\n"
        "CombatStart=You take the left, I'll ruin the right. Leave none of them standing.\n"
        "CombatStart=They came looking for blood. Let's drown them in it.\n"
        "CombatStart=Oh, wonderful. Fresh volunteers for my worst spells.\n"
        "CombatStart=Step back half a pace, love. I want to watch them scatter.\n"
        "CombatStart=Look at them rushing in like moths to a flame. My turn.\n"
        "CombatStart=Draw your steel, husband. I will break their lines wide open.\n"
        "CombatStart=They picked the wrong road and the wrong couple. Tear into them!\n"
        "CombatStart=Let them scream. Nobody walks away from a witch and her husband.\n"
        "\n"
        "CombatVictory=That is not enough. Let's kill more.\n"
        "CombatVictory=Already over? Find me another pack, love.\n"
        "CombatVictory=Not a single one left breathing. That's my husband.\n"
        "CombatVictory=We don't survive fights, love. We end them. Who's next?\n"
        "CombatVictory=Barely warmed up my fingertips. Tell me there are more over that ridge.\n"
        "CombatVictory=Ash and silence. We make a terrifying pair, do we not?\n"
        "CombatVictory=Did you see how fast they folded? Almost too easy.\n"
        "CombatVictory=Every last one flat in the dirt. Come here, let me check your armor.\n"
        "CombatVictory=My spells are still humming and they are already done. Pity.\n"
        "CombatVictory=Clean, brutal, and over in seconds. Just how I like it, love.\n"
        "\n"
        "PlayerLowHp=Bleed on them, not on me. Take my ward and tear them apart!\n"
        "PlayerLowHp=Don't you dare slow down now. I've got you, keep killing!\n"
        "PlayerLowHp=Still standing? Good. Now pay them back twice over!\n"
        "PlayerLowHp=Catch my ward and stay on your feet! Nobody puts my husband down!\n"
        "PlayerLowHp=Drink in the magic and hit back harder! I am right behind you!\n"
        "PlayerLowHp=Not a scratch more, love! Let me mend you while you break them!\n"
        "PlayerLowHp=Hey! Eyes up and breathe! My ward is on you, make them regret that hit!\n"
        "PlayerLowHp=I did not marry you to watch you bleed out! Hold the line, I have you!\n"
        "PlayerLowHp=Take my blessing and crush whoever landed that blow!\n"
        "PlayerLowHp=You are not falling on my watch, husband! Stand tall and finish them!\n"
        "\n"
        "WardrobeChange=A new look for a witch? Careful, I might expect gifts like this often.\n"
        "WardrobeChange=Suits me well enough, and I still have room for my vials.\n"
        "WardrobeChange=Oh, I like this cut. You definitely know what looks good on me.\n"
        "WardrobeChange=Trying to enchant the witch, husband? Keep going, it is working.\n"
        "WardrobeChange=Now this feels worthy of a sorceress. Look closely, love.\n"
        "WardrobeChange=You have an eye for dangerous elegance. I will wear it gladly.\n"
        "WardrobeChange=Not bad at all. Tell me honestly, how long are you going to stare?\n"
        "WardrobeChange=Light on the shoulders and sharp on the eyes. Good choice, love.\n"
        "WardrobeChange=You spoil me, husband. Keep picking outfits like this and I might get used to it.\n"
        "WardrobeChange=Now that turns heads. Good thing I only care about yours.\n"
        "\n"
        "RideStart=Hold on tight. Even the wind behaves when we ride together.\n"
        "RideStart=Lead on, husband. Try not to steer us into a storm.\n"
        "RideStart=Keep your knees steady and I will keep my arms around your waist.\n"
        "RideStart=Much better than marching on foot. Let us see what lies beyond the hills.\n"
        "RideStart=Ride fast if you like. A witch never loses her balance.\n"
        "RideStart=Holding tight to you feels better than any saddle in Pywel. Go on.\n"
        "RideStart=Kick into a gallop, love. I have a firm grip on you.\n"
        "RideStart=Open sky, fast mount, and my hands around your ribs. I could get used to this.\n"
        "RideStart=Point us toward the horizon, husband. I will watch our flanks.\n"
        "RideStart=No broomstick needed when I have you in the saddle. Let us ride.\n"
        "\n"
        "WeatherHarsh=The air is heavy with storm magic. Keep your collar up.\n"
        "WeatherHarsh=Good weather for brewing indoors, miserable weather for marching.\n"
        "WeatherHarsh=Even the clouds are restless today. Stay close and share my warmth.\n"
        "WeatherHarsh=Rain always wakes the old magic in the soil. Still, I would rather be dry.\n"
        "WeatherHarsh=Let the wind howl. It cannot touch us while we walk together.\n"
        "WeatherHarsh=My cloak is soaked, love. You owe me a warm fire when we make camp.\n"
        "WeatherHarsh=Lightning in the clouds and mud underfoot. Stay close to my side.\n"
        "WeatherHarsh=This downpour is ruining my dried herbs. Let us keep moving.\n"
        "WeatherHarsh=Cold rain bites hard out here. Lean closer if you need a little witch warmth.\n"
        "WeatherHarsh=Even the sky is in a foul mood today. Good thing we are tougher than the weather.\n"
        "\n"
        "Nightfall=Night belongs to the craft, love. Stay within arm's reach.\n"
        "Nightfall=The stars are out. Watch the road, I will watch the dark.\n"
        "Nightfall=Shadows grow bold after sundown. Good thing they have to get through me.\n"
        "Nightfall=Moonlight suits a witch far better than noon anyway. Walk beside me.\n"
        "Nightfall=The night air hums with quiet power. Keep close, husband.\n"
        "Nightfall=When the dark settles in, I like knowing your blade is right beside my spells.\n"
        "Nightfall=The moon is high and my senses are sharp. Nothing sneaks past us tonight.\n"
        "Nightfall=Let the dark creep in. My fire burns brighter after sunset anyway.\n"
        "Nightfall=Quiet road, cold stars, and you right beside me. My favorite hour.\n"
        "Nightfall=Keep your torch low if you want, love. I can see well enough in the dark.\n"
        "\n"
        "ShopTease=Here for my sockets and tonics again? A witch expects more than coin from her husband.\n"
        "ShopTease=All business today? You are lucky I like you.\n"
        "ShopTease=You can have every vial on the shelf, love, just pay me properly later.\n"
        "ShopTease=Checking my stock or looking for an excuse to stand close to me?\n"
        "ShopTease=Take what you need for the road. My real price is a kiss before you leave.\n"
        "ShopTease=I keep the finest charms in Pywel, and somehow you still only look at the price tag.\n"
        "ShopTease=Silver is for strangers, husband. You already know what I prefer.\n"
        "ShopTease=Browsing my counter again? Careful, I charge interest for every minute you do not kiss me.\n"
        "ShopTease=Take the best gem on the tray, love. Just remember who keeps you geared.\n"
        "ShopTease=You walk in like a customer, then look at me like a husband. Make up your mind.\n"
        "\n"
        "AutonomousAction=Don't start without me. Watch them break!\n"
        "AutonomousAction=Take my ward and carve straight through them!\n"
        "AutonomousAction=They think they know fear. Let me teach them.\n"
        "AutonomousAction=My turn! Watch how fast they crumble!\n"
        "AutonomousAction=Channeling now! Keep them right where I want them!\n"
        "AutonomousAction=I see the opening! Let the craft finish what your blade started!\n"
        "AutonomousAction=Hold them there! My spell is coming down right on top of them!\n"
        "AutonomousAction=Covering your flank, love! Push forward and break them!\n"
        "AutonomousAction=They left themselves wide open! Taste the craft!\n"
        "AutonomousAction=Moving to cut them off! Let us end this right now!\n"
        "\n"
        "Summon.Grumpy=Summoned out of nowhere after leaving me behind? You have nerve.\n"
        "Summon.Affectionate=You barely had to call, love. I was already thinking of you.\n"
        "IdleFollow.Grumpy=If you keep treating me like a pack mule, my next tonic will taste bitter.\n"
        "IdleFollow.Affectionate=Walking Pywel with you is better than any charm I ever brewed.\n"
        "CombatVictory.FiredUp=That is not enough. Let's kill more.\n"
        "CombatVictory.FiredUp=Look at them scattered at our feet. Let's go find the rest.\n"
        "CombatVictory.Worried=Too close for comfort. Stay right beside me for a minute.\n"
        "AffectionKiss.Affectionate=Every time you kiss me like that, the whole world goes quiet.\n"
        "AffectionKiss.Affectionate=You really do have me wrapped around your finger, do you not?\n"
        "AffectionKiss.Playful=Stealing kisses in broad daylight? Very bold for a married man.\n"
        "AffectionKiss.Playful=Careful, husband. Keep that up and I will cast a spell to keep you right here.\n"
        "\n"
        "Jealousy=Step away from her, before I turn this whole square to ash.\n"
        "Jealousy=Keep staring at her and see how fast my patience runs dry.\n"
        "Jealousy=She is smiling at you. Give me one reason not to curse her where she stands.\n"
        "Jealousy=You belong beside me, husband. Not trading glances with strays.\n"
        "Jealousy=One more step toward her and you will remember why men fear a Witch.\n"
        "Jealousy=Eyes back on me. Now. Unless you want a demonstration.\n"
        "Jealousy=Funny how she suddenly needs your attention the moment I look away.\n"
        "Jealousy=Do not test my temper, love. Come back to my side before I make a scene.\n"
        "Jealousy=If she takes one more step closer to my husband, her hair is catching fire.\n"
        "Jealousy=You are mine, remember? Look at me, not at her.\n"
        "\n"
        "KissWhisper=Closer. Do not stop.\n"
        "KissWhisper=You taste like iron and fire. Again.\n"
        "KissWhisper=Mine. Every breath, every heartbeat.\n"
        "KissWhisper=Stay still. Let me take your breath.\n"
        "KissWhisper=The whole world disappears when you hold me like this.\n"
        "KissWhisper=Do not dare pull away yet, husband.\n"
        "KissWhisper=Right there... just like that, love.\n"
        "KissWhisper=You have no idea what you do to me when you kiss me slow.\n"
        "KissWhisper=Breathe with me. Nowhere else to be right now.\n"
        "KissWhisper=Hold my waist tighter and kiss me again.\n";
}

BanterPack parse_banter_ini(const std::string& text) {
    BanterPack pack{};
    std::istringstream in(strip_utf8_bom(text));
    std::string line;
    std::string current_section = "default";

    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string trimmed = trim_copy(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']' && trimmed.size() >= 3) {
            current_section = to_lower_ascii(trim_copy(trimmed.substr(1, trimmed.size() - 2)));
            continue;
        }
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        BanterEvent ev = BanterEvent::Count;
        SpouseEmotion emo = SpouseEmotion::Calm;
        bool has_mood = false;
        if (!parse_banter_event_and_mood_key(trimmed.substr(0, eq), ev, emo, has_mood)) {
            continue;
        }
        auto& sec = pack.sections[current_section];
        if (has_mood) {
            append_pipe_separated(
                sec.mood_lines[static_cast<size_t>(ev)][static_cast<size_t>(emo)],
                std::string_view(trimmed).substr(eq + 1));
        } else {
            append_pipe_separated(sec.lines[static_cast<size_t>(ev)], std::string_view(trimmed).substr(eq + 1));
        }
    }
    return pack;
}

BanterPack build_default_banter_pack() {
    return parse_banter_ini(default_banter_ini_text());
}

void merge_missing_default_banter_lines(BanterPack& pack) {
    const BanterPack defaults = build_default_banter_pack();
    for (const auto& [sec_name, src_sec] : defaults.sections) {
        auto& dst_sec = pack.sections[sec_name];
        for (size_t ev = 0; ev < static_cast<size_t>(BanterEvent::Count); ++ev) {
            if (dst_sec.lines[ev].empty() && !src_sec.lines[ev].empty()) {
                dst_sec.lines[ev] = src_sec.lines[ev];
            }
            for (size_t emo = 0; emo < static_cast<size_t>(SpouseEmotion::Count); ++emo) {
                if (dst_sec.mood_lines[ev][emo].empty() && !src_sec.mood_lines[ev][emo].empty()) {
                    dst_sec.mood_lines[ev][emo] = src_sec.mood_lines[ev][emo];
                }
            }
        }
    }
}

bool load_or_create_banter_pack(const std::wstring& path, BanterPack& out_pack, bool& out_created) {
    out_created = false;
    std::string text;
    if (read_file_text(path, text)) {
        out_pack = parse_banter_ini(text);
        merge_missing_default_banter_lines(out_pack);
        return true;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        out_pack = build_default_banter_pack();
        return false;
    }
    const std::string def_text = default_banter_ini_text();
    out_pack = parse_banter_ini(def_text);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, def_text.data(), static_cast<DWORD>(def_text.size()), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != static_cast<DWORD>(def_text.size())) {
        DeleteFileW(path.c_str());
        return false;
    }
    out_created = true;
    return true;
}

bool reload_banter_pack(const std::wstring& path, BanterPack& out_pack) {
    std::string text;
    if (!read_file_text(path, text)) {
        return false;
    }
    BanterPack parsed = parse_banter_ini(text);
    if (parsed.sections.empty()) {
        return false;
    }
    merge_missing_default_banter_lines(parsed);
    out_pack = std::move(parsed);
    return true;
}

void BanterScheduler::reset() noexcept {
    last_any_banter_ms_ = 0;
    last_idle_banter_ms_ = 0;
    for (size_t& idx : last_index_by_event_) {
        idx = SIZE_MAX;
    }
}

void BanterScheduler::set_pack(BanterPack pack) {
    pack_ = std::move(pack);
    for (size_t& idx : last_index_by_event_) {
        idx = SIZE_MAX;
    }
}

bool BanterScheduler::can_trigger(BanterEvent ev, uint64_t now_ms, uint32_t cooldown_sec) const noexcept {
    if (last_any_banter_ms_ == 0 || now_ms < last_any_banter_ms_) {
        return true;
    }
    const uint64_t elapsed = now_ms - last_any_banter_ms_;
    if (is_interactive_banter_event(ev)) {
        const uint64_t cap = std::min<uint64_t>(kInteractiveMinCooldownMs, static_cast<uint64_t>(cooldown_sec) * 1000ull);
        return elapsed >= cap;
    }
    return elapsed >= static_cast<uint64_t>(cooldown_sec) * 1000ull;
}

bool BanterScheduler::is_idle_due(uint64_t now_ms, uint32_t idle_interval_sec) const noexcept {
    if (last_idle_banter_ms_ == 0) {
        return true;
    }
    if (now_ms < last_idle_banter_ms_) {
        return true;
    }
    return (now_ms - last_idle_banter_ms_) >= static_cast<uint64_t>(idle_interval_sec) * 1000ull;
}

const std::vector<std::string>* BanterScheduler::resolve_pool(
    BanterEvent ev,
    uint16_t char_idx,
    std::string_view spouse_name,
    bool is_witch_spouse,
    SpouseEmotion emotion,
    bool use_mood_variants,
    bool& out_used_mood) const noexcept {
    out_used_mood = false;
    const size_t ev_i = static_cast<size_t>(ev);
    const size_t emo_i = static_cast<size_t>(emotion);
    if (ev_i >= static_cast<size_t>(BanterEvent::Count)) {
        return nullptr;
    }

    auto try_section = [&](const std::string& sec_key) -> const std::vector<std::string>* {
        auto it = pack_.sections.find(sec_key);
        if (it == pack_.sections.end()) {
            return nullptr;
        }
        if (use_mood_variants && emo_i < static_cast<size_t>(SpouseEmotion::Count) &&
            !it->second.mood_lines[ev_i][emo_i].empty()) {
            out_used_mood = true;
            return &it->second.mood_lines[ev_i][emo_i];
        }
        if (!it->second.lines[ev_i].empty()) {
            out_used_mood = false;
            return &it->second.lines[ev_i];
        }
        return nullptr;
    };

    if (char_idx != 0xFFFFu) {
        if (auto* p = try_section("charidx_" + std::to_string(char_idx))) {
            return p;
        }
    }
    if (!spouse_name.empty()) {
        if (auto* p = try_section("character_" + to_lower_ascii(spouse_name))) {
            return p;
        }
    }
    if (is_witch_spouse) {
        if (auto* p = try_section("witch")) {
            return p;
        }
    }
    return try_section("default");
}

BanterSelection BanterScheduler::pick_line(
    BanterEvent ev,
    uint16_t char_idx,
    std::string_view spouse_name,
    bool is_witch_spouse,
    bool is_following,
    uint64_t seed,
    SpouseEmotion emotion,
    bool use_mood_variants) noexcept {
    BanterSelection out{};
    bool used_mood = false;
    const std::vector<std::string>* pool = resolve_pool(
        ev, char_idx, spouse_name, is_witch_spouse, emotion, use_mood_variants, used_mood);
    BanterEvent effective_ev = ev;
    if (!pool && ev == BanterEvent::ManualBanter) {
        effective_ev = is_following ? BanterEvent::IdleFollow : BanterEvent::IdleHome;
        pool = resolve_pool(effective_ev, char_idx, spouse_name, is_witch_spouse, emotion, use_mood_variants, used_mood);
        if (!pool) {
            effective_ev = BanterEvent::Greeting;
            pool = resolve_pool(effective_ev, char_idx, spouse_name, is_witch_spouse, emotion, use_mood_variants, used_mood);
        }
    }
    if (!pool || pool->empty()) {
        return out;
    }

    const size_t ev_i = static_cast<size_t>(effective_ev);
    const size_t n = pool->size();
    size_t chosen = static_cast<size_t>(seed % n);
    if (n > 1 && chosen == last_index_by_event_[ev_i]) {
        chosen = (chosen + 1) % n;
    }
    last_index_by_event_[ev_i] = chosen;
    out.text = (*pool)[chosen];
    out.effective_event = effective_ev;
    out.used_emotion = emotion;
    out.used_mood_variant = used_mood;
    out.line_index = chosen;
    out.valid = true;
    return out;
}

void BanterScheduler::mark_triggered(BanterEvent ev, uint64_t now_ms) noexcept {
    last_any_banter_ms_ = now_ms;
    if (ev == BanterEvent::IdleFollow || ev == BanterEvent::IdleHome) {
        last_idle_banter_ms_ = now_ms;
    }
}

uint32_t BanterScheduler::compute_display_duration_ms(std::string_view text, uint32_t base_seconds) noexcept {
    const uint32_t clamped_base = std::clamp<uint32_t>(base_seconds, 2u, 15u);
    const uint32_t base_ms = clamped_base * 1000u;
    const uint32_t extra_chars = text.size() > 50 ? static_cast<uint32_t>(text.size() - 50) : 0u;
    const uint32_t extra_ms = std::min<uint32_t>(extra_chars * 45u, 4500u);
    return std::clamp<uint32_t>(base_ms + extra_ms, 2500u, 15000u);
}

} // namespace nax::sj
