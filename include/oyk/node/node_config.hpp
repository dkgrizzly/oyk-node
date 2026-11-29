// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 KR4OYK - David Kuder

#pragma once

#include "oyk/ax25/callsign.hpp"
#include "oyk/core/line_ending.hpp"
#include "oyk/node/logger.hpp"
#include "oyk/radio/radio_interface.hpp"
#include "oyk/radio/rig_control.hpp"
#include "oyk/ui/theme.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace oyk::node {

struct BbsConfig {
    bool enabled = true;
    uint8_t ssid = 11;                   // Default SSID 11 -> <node base callsign>-11
    ax25::Callsign callsign;             // Optional explicit callsign override
    ax25::Callsign alias{"OYKBBS", 0};   // Optional BBS alias
    std::string mail_path = "mail/";     // Directory for persisted M<id>.MSG files
    bool files_enabled = true;           // Enable/disable BBS files area commands
    bool files_case_insensitive = true;  // Case-insensitive lookup (exact -> UPPER -> lower -> glob)
    std::string files_path = "files/";   // Root directory for BBS downloadable files area
    std::string welcome = "Welcome to OYK Packet BBS! Type H for help, B to exit.";
    std::size_t max_msg_bytes = 8192;
};

struct ChatConfig {
    bool enabled = true;
    uint8_t ssid = 12;                  // Default SSID 12 -> <node base callsign>-12
    ax25::Callsign callsign;            // Optional explicit callsign override
    ax25::Callsign alias{"OYKCHT", 0};  // Optional chat alias
    std::string default_topic = "Lobby";
    std::string welcome = "Welcome to OYK Packet Chat! Type /h for help, /q to leave.";
};

struct PassThruConfig {
    bool present = false;
    bool autostart = false;
    bool standalone = false;
    std::string port = "ser0";
    uint32_t baud = 115200;
    std::string flow = "hardware";
    bool echo = false;
    core::LineEnding eol = core::LineEnding::CRLF;
};

struct NodeConfig {
    static constexpr uint8_t DEFAULT_NODE_SSID = 7;
    static constexpr uint8_t DEFAULT_TERMINAL_SSID = 1;

    ax25::Callsign callsign{"N0CALL", DEFAULT_NODE_SSID};
    uint8_t terminal_ssid = DEFAULT_TERMINAL_SSID;
    ax25::Callsign alias{"OYKNOD", 0};
    std::string welcome_text = "Type HELP or ? for commands.";
    std::string info_text = "OYK NODE";
    std::string source_path; // Path of loaded config file (empty if built-in defaults)
    core::LineEnding line_ending = core::platform_default_line_ending();
    bool has_detected_line_ending = false;

    LogConfig logging;
    BbsConfig bbs;
    ChatConfig chat;
    radio::RigConfig rig;
    PassThruConfig passthru;
    std::string banlist_path;     // Optional override from banlist= in [node]
    std::string interfaces_file;  // Optional interfaces= include path in [node] (empty = inline in node.cfg)
    std::string peers_file;       // Optional peers= include path in [node] (empty = inline in node.cfg)
    std::string theme_name;       // Optional theme= selection in [node] (empty = port default)
    std::string themes_file;      // Optional themes= include path in [node] (empty = inline in node.cfg)

    bool accept_incoming_default = true;
    bool allow_flash_logging = false;
    radio::LearnedPeerPolicy learned_peer_policy = radio::LearnedPeerPolicy::Inbound;
    std::string new_user_welcome;
    std::size_t paclen = 236;
    uint8_t maxframe = 4;
    uint32_t t1_ms = 3000;
    uint8_t n2_retries = 5;
    uint32_t idle_timeout_sec = 600;
    uint32_t beacon_interval_sec = 0; // 0 = disabled

    std::vector<std::string> banned_callsigns; // Legacy inline ban= support if present
    std::vector<radio::RadioInterfaceConfig> interfaces;
    std::vector<radio::PeerConfig> peers;
    std::vector<ui::ThemeConfig> themes;

    // Resolves banlist.cfg path: explicit `banlist=` override if set,
    // otherwise `banlist.cfg` in the same directory as `source_path` (or `./banlist.cfg`).
    std::string resolved_banlist_path() const;

    // Resolves optional `interfaces=` include path relative to `source_path` (empty if inline).
    std::string resolved_interfaces_path() const;

    // Resolves optional `peers=` include path relative to `source_path` (empty if inline).
    std::string resolved_peers_path() const;

    // Resolves optional `themes=` include path relative to `source_path` (empty if inline).
    std::string resolved_themes_path() const;

    // Resolves BBS callsign: explicit bbs.callsign if valid, else <callsign.base()>-<bbs.ssid>.
    ax25::Callsign resolved_bbs_callsign() const;

    // Resolves BBS mail storage directory relative to config file directory if relative.
    std::string resolved_bbs_mail_path() const;

    // Resolves BBS files area root directory relative to config file directory if relative.
    std::string resolved_bbs_files_path() const;

    // Resolves logging directory relative to config file directory if relative.
    std::string resolved_log_path() const;

    // Resolves CHAT callsign: explicit chat.callsign if valid, else <callsign.base()>-<chat.ssid>.
    ax25::Callsign resolved_chat_callsign() const;

    // Resolves outgoing / local Terminal callsign: <callsign.base()>-<terminal_ssid>.
    ax25::Callsign resolved_terminal_callsign() const;

    // Strict parser rejecting non-digits or values outside 0..15.
    static std::optional<uint8_t> parse_ssid_strict(std::string_view text);

    // Parses a callsign from config or CLI. If no explicit '-SSID' is present,
    // takes the value as the base callsign and applies `default_ssid` (default 7).
    static std::optional<ax25::Callsign> parse_callsign_with_default_ssid(
        std::string_view text, uint8_t default_ssid = DEFAULT_NODE_SSID);

    static NodeConfig make_default();

    // Returns default config search paths in priority order:
    //   1. ~/.oyk/node.cfg
    //   2. /etc/oyk/node.cfg
    //   3. ./node.cfg
    static std::vector<std::string> default_search_paths();

    // Returns the first existing readable config file from `search_paths`.
    static std::optional<std::string> find_default_config(
        const std::vector<std::string>& search_paths = default_search_paths());

    static bool load_from_file(const std::string& path, NodeConfig& out, std::string& error_out);
    bool save_to_file(const std::string& path = "") const;
};

// Derives the next unused interface ID (e.g. "axudp1", "kiss0") from a driver type.
std::string derive_default_iface_id(const std::vector<radio::RadioInterfaceConfig>& existing,
                                    const std::string& iface_type);

// Derives the next unused peer instance ID (e.g. "r3mot-7") from a callsign.
std::string derive_default_peer_id(const std::vector<radio::PeerConfig>& existing,
                                   const std::string& callsign);

radio::LearnedPeerPolicy parse_learned_peer_policy(
    std::string_view text,
    radio::LearnedPeerPolicy fallback = radio::LearnedPeerPolicy::Inbound);
std::string learned_peer_policy_to_string(radio::LearnedPeerPolicy policy);

// Splits a legacy inline peer spec ("CALL@host:port", "CALL host:port", "host:port") into a PeerConfig.
bool parse_legacy_peer_spec(const std::string& raw,
                            const std::string& iface_id,
                            uint16_t default_port,
                            const std::vector<radio::PeerConfig>& existing,
                            radio::PeerConfig& out);

} // namespace oyk::node
