#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <stdlib.h>

#include "extensions/extension_config.h"
#include "extensions/omv/omv_client.h"

namespace omv {
namespace {

template <typename NetworkClient>
bool send_http_request(
    NetworkClient& network_client,
    const String& url,
    const String& payload,
    const String& cookie,
    String& new_cookie,
    JsonDocument& response,
    String& error,
    bool capture_cookie
) {
    HTTPClient http;
    if (!http.begin(network_client, url)) {
        error = "OMV HTTP init failed";
        return false;
    }

    if (capture_cookie) {
        const char* header_keys[] = {"Set-Cookie"};
        http.collectHeaders(header_keys, 1);
    }
    if (!cookie.isEmpty()) {
        http.addHeader("Cookie", cookie);
    }
    http.addHeader("Content-Type", "application/json");
    const int response_code = http.POST(payload);
    const String body = http.getString();
    if (capture_cookie) {
        String set_cookie = http.header("Set-Cookie");
        const int separator = set_cookie.indexOf(';');
        if (separator >= 0) {
            set_cookie = set_cookie.substring(0, separator);
        }
        new_cookie = set_cookie;
    }

    if (response_code < 200 || response_code >= 300) {
        error = "OMV HTTP ";
        error += response_code;
        http.end();
        return false;
    }

    const DeserializationError parse_error = deserializeJson(response, body);
    http.end();
    if (parse_error) {
        error = "Invalid OMV JSON";
        return false;
    }
    return true;
}

uint64_t parse_uint64(JsonVariant value) {
    const String text = value.as<String>();
    return strtoull(text.c_str(), nullptr, 10);
}

JsonArray response_array(JsonDocument& response) {
    JsonVariant result = response["response"];
    if (result.is<JsonArray>()) {
        return result.as<JsonArray>();
    }
    if (result["data"].is<JsonArray>()) {
        return result["data"].as<JsonArray>();
    }
    return JsonArray();
}

}  // namespace

String Client::base_url() const {
    String url = extension_config::omv_tls ? "https://" : "http://";
    url += extension_config::omv_host;
    url += ":";
    url += extension_config::omv_port;
    url += "/rpc.php";
    return url;
}

bool Client::send_payload(
    const String& payload,
    JsonDocument& response,
    bool capture_cookie
) {
    if (WiFi.status() != WL_CONNECTED) {
        last_error_ = "WiFi disconnected";
        return false;
    }
    if (extension_config::omv_host[0] == '\0') {
        last_error_ = "OMV host missing";
        return false;
    }

    String new_cookie;
    if (extension_config::omv_tls) {
        WiFiClientSecure tls_client;
        if (extension_config::omv_tls_insecure) {
            tls_client.setInsecure();
        } else {
            if (extension_config::omv_ca_cert[0] == '\0') {
                last_error_ = "OMV CA missing";
                return false;
            }
            tls_client.setCACert(extension_config::omv_ca_cert);
        }
        if (!send_http_request(
                tls_client,
                base_url(),
                payload,
                cookie_,
                new_cookie,
                response,
                last_error_,
                capture_cookie)) {
            return false;
        }
    } else {
        WiFiClient network_client;
        if (!send_http_request(
                network_client,
                base_url(),
                payload,
                cookie_,
                new_cookie,
                response,
                last_error_,
                capture_cookie)) {
            return false;
        }
    }

    if (capture_cookie && !new_cookie.isEmpty()) {
        cookie_ = new_cookie;
    }
    return true;
}

bool Client::login(const String& username, const String& password) {
    if (username.isEmpty() || password.isEmpty()) {
        last_error_ = "OMV credentials missing";
        return false;
    }

    JsonDocument request;
    request["service"] = "session";
    request["method"] = "login";
    JsonObject params = request["params"].to<JsonObject>();
    params["username"] = username;
    params["password"] = password;

    String payload;
    serializeJson(request, payload);
    JsonDocument response;
    cookie_ = "";
    if (!send_payload(payload, response, true)) {
        return false;
    }
    if (!response["error"].isNull()) {
        last_error_ = response["error"]["message"] | "OMV login failed";
        cookie_ = "";
        return false;
    }
    const String session_id = response["response"]["sessionid"] | "";
    if (session_id.isEmpty()) {
        last_error_ = "OMV session ID missing";
        cookie_ = "";
        return false;
    }
    cookie_ = "OPENMEDIAVAULT-SESSIONID=" + session_id;
    return true;
}

bool Client::call(
    const char* service,
    const char* method,
    const String& params_json,
    JsonDocument& response
) {
    String payload = "{\"service\":\"";
    payload += service;
    payload += "\",\"method\":\"";
    payload += method;
    payload += "\",\"params\":";
    payload += params_json.isEmpty() ? "null" : params_json;
    payload += "}";

    if (!send_payload(payload, response, false)) {
        return false;
    }
    if (!response["error"].isNull()) {
        last_error_ = response["error"]["message"] | "OMV RPC failed";
        return false;
    }
    return true;
}

bool Client::refresh(
    const String& username,
    const String& password,
    FilesystemStatus* filesystems,
    size_t filesystem_capacity,
    size_t& filesystem_count,
    ShareStatus* shares,
    size_t share_capacity,
    size_t& share_count,
    DiskStatus* disks,
    size_t disk_capacity,
    size_t& disk_count
) {
    filesystem_count = 0;
    share_count = 0;
    disk_count = 0;
    if (!login(username, password)) {
        return false;
    }

    JsonDocument filesystem_response;
    if (!call(
            "FileSystemMgmt",
            "enumerateMountedFilesystems",
            "{\"includeroot\":true}",
            filesystem_response)) {
        return false;
    }
    JsonArray filesystem_rows = response_array(filesystem_response);
    if (filesystem_rows.isNull()) {
        last_error_ = "OMV filesystem data missing";
        return false;
    }
    for (JsonObject row : filesystem_rows) {
        if (filesystem_count >= filesystem_capacity) {
            break;
        }
        FilesystemStatus& filesystem = filesystems[filesystem_count++];
        filesystem.device =
            row["canonicaldevicefile"] | row["devicefile"] | "-";
        filesystem.label = row["label"] | "";
        filesystem.type = row["type"] | "-";
        filesystem.mountpoint = row["mountpoint"] | "-";
        filesystem.used = row["used"] | "";
        filesystem.available = parse_uint64(row["available"]);
        filesystem.size = parse_uint64(row["size"]);
        filesystem.percentage = row["percentage"] | -1;
    }

    JsonDocument share_response;
    if (!call(
            "ShareMgmt",
            "enumerateSharedFolders",
            "{\"start\":0,\"limit\":100}",
            share_response)) {
        return false;
    }
    JsonArray share_rows = response_array(share_response);
    if (share_rows.isNull()) {
        last_error_ = "OMV share data missing";
        return false;
    }
    for (JsonObject row : share_rows) {
        if (share_count >= share_capacity) {
            break;
        }
        ShareStatus& share = shares[share_count++];
        share.name = row["name"] | "-";
        share.device = row["device"] | "";
        share.absolute_path = row["absdirpath"] | "";
        share.status = row["status"] | "-";
    }

    JsonDocument disk_response;
    if (!call("DiskMgmt", "enumerateDevices", "null", disk_response)) {
        return false;
    }
    JsonArray disk_rows = response_array(disk_response);
    if (disk_rows.isNull()) {
        last_error_ = "OMV disk data missing";
        return false;
    }
    for (JsonObject row : disk_rows) {
        if (disk_count >= disk_capacity) {
            break;
        }
        DiskStatus& disk = disks[disk_count++];
        disk.device = row["devicefile"] | row["canonicaldevicefile"] | "-";
        disk.model = row["model"] | row["description"] | "-";
        disk.size = parse_uint64(row["size"]);
        disk.temperature = row["temperature"] | "-";
    }

    return true;
}

}  // namespace omv
