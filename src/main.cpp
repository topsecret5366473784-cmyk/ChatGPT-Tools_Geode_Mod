#include <Geode/Geode.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/ui/Notification.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>

using namespace geode::prelude;

namespace chatgpt_tools {
    struct InputEvent {
        uint64_t frame = 0;
        int button = 1;
        bool down = false;
        bool player2 = false;
    };

    static float s_speed = 1.0f;
    static bool s_recording = false;
    static bool s_playing = false;
    static uint64_t s_frame = 0;
    static size_t s_playIndex = 0;
    static std::vector<InputEvent> s_events;
    static bool s_injectedInput = false;
    static CCTextInputNode* s_macroNameInput = nullptr;

    static std::string macroName() {
        if (!s_macroNameInput) return {};
        auto raw = std::string(s_macroNameInput->getString());
        std::string safe;
        for (unsigned char ch : raw) {
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                (ch >= '0' && ch <= '9') || ch == '-' || ch == '_') {
                safe.push_back(static_cast<char>(ch));
            }
        }
        return safe.substr(0, 40);
    }

    static std::filesystem::path macroDir() {
        auto dir = std::filesystem::path(Mod::get()->getSaveDir().string()) / "macros";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir;
    }

    static std::filesystem::path namedMacroPath() {
        auto name = macroName();
        if (name.empty()) return {};
        return macroDir() / (name + ".gptmacro");
    }

    static void stopMacro() {
        s_recording = false;
        s_playing = false;
        s_playIndex = 0;
    }

    static void recordInput(bool down, PlayerButton button, bool player2) {
        if (!s_recording || s_injectedInput) return;
        s_events.push_back({s_frame, static_cast<int>(button), down, player2});
    }

    static void saveMacro() {
        if (s_events.empty()) {
            Notification::create("No macro events to save", NotificationIcon::Warning)->show();
            return;
        }
        auto path = namedMacroPath();
        if (path.empty()) {
            Notification::create("Enter a macro name (letters, numbers, - or _)", NotificationIcon::Warning)->show();
            return;
        }
        matjson::Value root = matjson::Value::object();
        root["format"] = "chatgpt-tools-macro";
        root["version"] = 1;
        root["events"] = matjson::Value::array();
        for (auto const& event : s_events) {
            matjson::Value item = matjson::Value::object();
            item["frame"] = event.frame;
            item["button"] = event.button;
            item["down"] = event.down;
            item["player2"] = event.player2;
            root["events"].push(item);
        }
        std::ofstream output(path, std::ios::binary);
        output << root.dump(2);
        bool saved = output.good();
        Notification::create(saved ? "Macro saved" : "Could not save macro",
            saved ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }

    static void loadMacro() {
        auto path = namedMacroPath();
        if (path.empty()) {
            Notification::create("Enter a macro name (letters, numbers, - or _)", NotificationIcon::Warning)->show();
            return;
        }
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            Notification::create("No saved macro found", NotificationIcon::Warning)->show();
            return;
        }
        std::string jsonText((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        auto parsed = matjson::parse(jsonText);
        if (!parsed) {
            Notification::create("Macro file is invalid", NotificationIcon::Error)->show();
            return;
        }
        auto events = parsed.unwrap()["events"];
        if (!events.isArray()) {
            Notification::create("Macro file is invalid", NotificationIcon::Error)->show();
            return;
        }
        s_events.clear();
        for (auto const& item : events) {
            s_events.push_back({
                item["frame"].asUInt().unwrapOr(0),
                static_cast<int>(item["button"].asInt().unwrapOr(1)),
                item["down"].asBool().unwrapOr(false),
                item["player2"].asBool().unwrapOr(false)
            });
        }
        Notification::create("Macro loaded", NotificationIcon::Success)->show();
    }

    static void beginPlayback() {
        if (s_events.empty()) {
            loadMacro();
            if (s_events.empty()) return;
        }
        s_recording = false;
        s_playing = true;
        s_frame = 0;
        s_playIndex = 0;
        Notification::create("Macro playback started", NotificationIcon::Info)->show();
    }

    // Lightweight first-pass control panel. Later UI pass will replace text buttons
    // with the final Geometry Dash-styled popup and custom ChatGPT emblem.
    class ToolsPopup : public FLAlertLayer {
    protected:
        bool init() {
            if (!FLAlertLayer::init(150.f)) return false;
            this->m_scene = CCScene::get();
            auto win = CCDirector::get()->getWinSize();
            auto title = CCLabelBMFont::create("CHATGPT TOOLS", "bigFont.fnt");
            title->setScale(0.55f);
            title->setPosition({win.width / 2, win.height / 2 + 72.f});
            this->addChild(title);

            auto makeButton = [this](char const* text, float x, float y, SEL_MenuHandler callback) {
                auto label = CCLabelBMFont::create(text, "goldFont.fnt");
                label->setScale(0.45f);
                auto sprite = ButtonSprite::create(text, 0, true, "goldFont.fnt", "GJ_button_01.png", 30.f, 0.7f);
                auto item = CCMenuItemSpriteExtra::create(sprite, this, callback);
                item->setPosition({x, y});
                return item;
            };
            auto menu = CCMenu::create();
            menu->addChild(makeButton("REC", -88.f, 28.f, menu_selector(ToolsPopup::onRecord)));
            menu->addChild(makeButton("STOP", 0.f, 28.f, menu_selector(ToolsPopup::onStop)));
            menu->addChild(makeButton("PLAY", 88.f, 28.f, menu_selector(ToolsPopup::onPlay)));
            menu->addChild(makeButton("SAVE", -48.f, -24.f, menu_selector(ToolsPopup::onSave)));
            menu->addChild(makeButton("LOAD", 48.f, -24.f, menu_selector(ToolsPopup::onLoad)));
            menu->setPosition({win.width / 2, win.height / 2});
            this->addChild(menu);

            auto macroInput = CCTextInputNode::create(190.f, 30.f, "Macro name", "bigFont.fnt");
            macroInput->setPosition({win.width / 2, win.height / 2 + 55.f});
            macroInput->setID("macro-name-input");
            this->addChild(macroInput);
            s_macroNameInput = macroInput;

            auto speedText = CCLabelBMFont::create(
                fmt::format("SPEED: {:.3f}x", s_speed).c_str(), "bigFont.fnt");
            speedText->setScale(0.42f);
            speedText->setPosition({win.width / 2, win.height / 2 - 68.f});
            speedText->setID("speed-label");
            this->addChild(speedText);

            auto speedMenu = CCMenu::create();
            auto slower = CCMenuItemSpriteExtra::create(
                ButtonSprite::create("-", 30, true, "goldFont.fnt", "GJ_button_01.png", 30.f, 0.7f),
                this, menu_selector(ToolsPopup::onSlower));
            auto faster = CCMenuItemSpriteExtra::create(
                ButtonSprite::create("+", 30, true, "goldFont.fnt", "GJ_button_01.png", 30.f, 0.7f),
                this, menu_selector(ToolsPopup::onFaster));
            auto reset = CCMenuItemSpriteExtra::create(
                ButtonSprite::create("1x", 30, true, "goldFont.fnt", "GJ_button_02.png", 30.f, 0.7f),
                this, menu_selector(ToolsPopup::onResetSpeed));
            slower->setPosition({-70.f, -72.f});
            reset->setPosition({0.f, -72.f});
            faster->setPosition({70.f, -72.f});
            speedMenu->addChild(slower);
            speedMenu->addChild(reset);
            speedMenu->addChild(faster);
            speedMenu->setPosition({win.width / 2, win.height / 2});
            this->addChild(speedMenu);
            return true;
        }

        void refreshSpeedLabel() {
            if (auto label = this->getChildByID("speed-label")) {
                static_cast<CCLabelBMFont*>(label)->setString(fmt::format("SPEED: {:.3f}x", s_speed).c_str());
            }
        }
        void onRecord(CCObject*) { s_events.clear(); s_frame = 0; s_recording = true; s_playing = false; Notification::create("Recording macro", NotificationIcon::Info)->show(); }
        void onStop(CCObject*) { stopMacro(); Notification::create("Macro stopped", NotificationIcon::Info)->show(); }
        void onPlay(CCObject*) { beginPlayback(); }
        void onSave(CCObject*) { saveMacro(); }
        void onLoad(CCObject*) { loadMacro(); }
        void onSlower(CCObject*) { s_speed = std::max(0.001f, s_speed - 0.001f); refreshSpeedLabel(); }
        void onFaster(CCObject*) { s_speed = std::min(10.0f, s_speed + 0.001f); refreshSpeedLabel(); }
        void onResetSpeed(CCObject*) { s_speed = 1.0f; refreshSpeedLabel(); }
    public:
        static ToolsPopup* create() {
            auto ret = new ToolsPopup();
            if (ret && ret->init()) { ret->autorelease(); return ret; }
            CC_SAFE_DELETE(ret);
            return nullptr;
        }
    };

    static void openPopup() { ToolsPopup::create()->show(); }
}

class $modify(ChatGPTScheduler, CCScheduler) {
    void update(float dt) {
        CCScheduler::update(dt * chatgpt_tools::s_speed);
    }
};

class $modify(ChatGPTMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        auto label = CCLabelBMFont::create("AI", "bigFont.fnt");
        label->setScale(0.55f);
        auto sprite = CircleButtonSprite::create(label, CircleBaseColor::Green, CircleBaseSize::Small);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(ChatGPTMenuLayer::onOpenTools));
        button->setID("chatgpt-tools-open-button");
        auto menu = CCMenu::create();
        menu->addChild(button);
        auto win = CCDirector::get()->getWinSize();
        menu->setPosition({win.width - 46.f, win.height - 170.f});
        this->addChild(menu, 100);
        return true;
    }
    void onOpenTools(CCObject*) { chatgpt_tools::openPopup(); }
};

class $modify(ChatGPTPlayLayer, PlayLayer) {
    void update(float dt) {
        PlayLayer::update(dt);
        ++chatgpt_tools::s_frame;
        if (!chatgpt_tools::s_playing) return;
        while (chatgpt_tools::s_playIndex < chatgpt_tools::s_events.size() &&
               chatgpt_tools::s_events[chatgpt_tools::s_playIndex].frame <= chatgpt_tools::s_frame) {
            auto const& event = chatgpt_tools::s_events[chatgpt_tools::s_playIndex++];
            chatgpt_tools::s_injectedInput = true;
            this->handleButton(event.down, event.button, !event.player2);
            chatgpt_tools::s_injectedInput = false;
        }
        if (chatgpt_tools::s_playIndex >= chatgpt_tools::s_events.size()) {
            chatgpt_tools::s_playing = false;
            Notification::create("Macro playback finished", NotificationIcon::Success)->show();
        }
    }
};

class $modify(ChatGPTPlayerObject, PlayerObject) {
    bool pushButton(PlayerButton button) {
        auto layer = PlayLayer::get();
        bool p2 = layer && this == layer->m_player2;
        chatgpt_tools::recordInput(true, button, p2);
        return PlayerObject::pushButton(button);
    }
    bool releaseButton(PlayerButton button) {
        auto layer = PlayLayer::get();
        bool p2 = layer && this == layer->m_player2;
        chatgpt_tools::recordInput(false, button, p2);
        return PlayerObject::releaseButton(button);
    }
};
