#include "framework.h"
#include "OnlineChat.h"

#include <winhttp.h>
#include <commctrl.h>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "winhttp.lib")

#define MAX_LOADSTRING 100

HINSTANCE hInst;
WCHAR szTitle[MAX_LOADSTRING];
WCHAR szWindowClass[MAX_LOADSTRING];

namespace
{
    constexpr int IdEmail = 1001;
    constexpr int IdPassword = 1002;
    constexpr int IdDisplayName = 1003;
    constexpr int IdUsername = 1004;
    constexpr int IdLogin = 1005;
    constexpr int IdRegister = 1006;
    constexpr int IdProfile = 1007;
    constexpr int IdCurrentPassword = 1008;
    constexpr int IdNewPassword = 1009;
    constexpr int IdChangePassword = 1010;
    constexpr int IdSearch = 1011;
    constexpr int IdSearchButton = 1012;
    constexpr int IdSearchResults = 1013;
    constexpr int IdStartConversation = 1014;
    constexpr int IdConversations = 1015;
    constexpr int IdMessage = 1016;
    constexpr int IdSend = 1017;
    constexpr int IdLogout = 1018;
    constexpr UINT_PTR RefreshTimer = 1;

    struct User
    {
        std::wstring id;
        std::wstring displayName;
        std::wstring username;
    };

    struct Conversation
    {
        std::wstring id;
        User other;
    };

    struct Message
    {
        std::wstring senderId;
        std::wstring senderName;
        std::wstring text;
        std::wstring sentAt;
    };

    HWND controls[20]{};
    std::wstring apiBaseUrl = L"http://localhost:5080";
    std::wstring token;
    User currentUser;
    std::vector<User> searchResults;
    std::vector<Conversation> conversations;
    std::vector<Message> messages;
    std::wstring activeConversationId;
    std::wstring activeConversationTitle;
    int messageScrollOffset = 0;
    bool authenticated = false;
    HWND mainWindow = nullptr;

    std::wstring ReadText(HWND window)
    {
        const int length = GetWindowTextLengthW(window);
        std::wstring text(static_cast<size_t>(length) + 1, L'\0');
        GetWindowTextW(window, text.data(), length + 1);
        text.resize(static_cast<size_t>(length));
        return text;
    }

    std::string WideToUtf8(const std::wstring& value)
    {
        if (value.empty())
        {
            return {};
        }
        const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(),
            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
            result.data(), length, nullptr, nullptr);
        return result;
    }

    std::wstring Utf8ToWide(const std::string& value)
    {
        if (value.empty())
        {
            return {};
        }
        const int length = MultiByteToWideChar(CP_UTF8, 0, value.data(),
            static_cast<int>(value.size()), nullptr, 0);
        std::wstring result(static_cast<size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
            result.data(), length);
        return result;
    }

    std::string JsonEscape(const std::wstring& value)
    {
        std::string output;
        for (const char character : WideToUtf8(value))
        {
            if (character == '"' || character == '\\')
            {
                output.push_back('\\');
            }
            if (character == '\n')
            {
                output += "\\n";
            }
            else if (character == '\r')
            {
                output += "\\r";
            }
            else if (character == '\t')
            {
                output += "\\t";
            }
            else
            {
                output.push_back(character);
            }
        }
        return output;
    }

    std::wstring UrlEncode(const std::wstring& value)
    {
        constexpr wchar_t hex[] = L"0123456789ABCDEF";
        std::wstring encoded;
        for (const unsigned char byte : WideToUtf8(value))
        {
            if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
                (byte >= '0' && byte <= '9') || byte == '_' || byte == '.' || byte == '-')
            {
                encoded.push_back(static_cast<wchar_t>(byte));
            }
            else
            {
                encoded.push_back(L'%');
                encoded.push_back(hex[byte >> 4]);
                encoded.push_back(hex[byte & 0x0f]);
            }
        }
        return encoded;
    }

    void AppendUtf8(std::string& output, unsigned int codePoint)
    {
        if (codePoint <= 0x7f)
        {
            output.push_back(static_cast<char>(codePoint));
        }
        else if (codePoint <= 0x7ff)
        {
            output.push_back(static_cast<char>(0xc0 | (codePoint >> 6)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
        }
        else if (codePoint <= 0xffff)
        {
            output.push_back(static_cast<char>(0xe0 | (codePoint >> 12)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
        }
        else
        {
            output.push_back(static_cast<char>(0xf0 | (codePoint >> 18)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
        }
    }

    std::wstring JsonString(const std::string& json, const std::string& key, size_t start = 0)
    {
        const std::string marker = "\"" + key + "\":";
        size_t position = json.find(marker, start);
        if (position == std::string::npos)
        {
            return {};
        }
        position += marker.size();
        while (position < json.size() && (json[position] == ' ' || json[position] == '\t'))
        {
            ++position;
        }
        if (position >= json.size() || json[position] != '"')
        {
            return {};
        }
        ++position;
        std::string value;
        bool escaped = false;
        for (; position < json.size(); ++position)
        {
            const char character = json[position];
            if (escaped)
            {
                switch (character)
                {
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                case 'u':
                {
                    if (position + 4 >= json.size())
                    {
                        return {};
                    }
                    unsigned int codePoint = 0;
                    for (size_t digit = position + 1; digit <= position + 4; ++digit)
                    {
                        const char hex = json[digit];
                        codePoint <<= 4;
                        if (hex >= '0' && hex <= '9')
                        {
                            codePoint |= static_cast<unsigned int>(hex - '0');
                        }
                        else if (hex >= 'a' && hex <= 'f')
                        {
                            codePoint |= static_cast<unsigned int>(hex - 'a' + 10);
                        }
                        else if (hex >= 'A' && hex <= 'F')
                        {
                            codePoint |= static_cast<unsigned int>(hex - 'A' + 10);
                        }
                        else
                        {
                            return {};
                        }
                    }
                    position += 4;
                    if (codePoint >= 0xd800 && codePoint <= 0xdbff &&
                        position + 6 < json.size() && json[position + 1] == '\\' &&
                        json[position + 2] == 'u')
                    {
                        unsigned int lowSurrogate = 0;
                        for (size_t digit = position + 3; digit <= position + 6; ++digit)
                        {
                            const char hex = json[digit];
                            lowSurrogate <<= 4;
                            if (hex >= '0' && hex <= '9')
                            {
                                lowSurrogate |= static_cast<unsigned int>(hex - '0');
                            }
                            else if (hex >= 'a' && hex <= 'f')
                            {
                                lowSurrogate |= static_cast<unsigned int>(hex - 'a' + 10);
                            }
                            else if (hex >= 'A' && hex <= 'F')
                            {
                                lowSurrogate |= static_cast<unsigned int>(hex - 'A' + 10);
                            }
                            else
                            {
                                return {};
                            }
                        }
                        if (lowSurrogate < 0xdc00 || lowSurrogate > 0xdfff)
                        {
                            return {};
                        }
                        codePoint = 0x10000 + ((codePoint - 0xd800) << 10) + (lowSurrogate - 0xdc00);
                        position += 6;
                    }
                    AppendUtf8(value, codePoint);
                    break;
                }
                default: value.push_back(character); break;
                }
                escaped = false;
            }
            else if (character == '\\')
            {
                escaped = true;
            }
            else if (character == '"')
            {
                break;
            }
            else
            {
                value.push_back(character);
            }
        }
        return Utf8ToWide(value);
    }

    std::vector<std::pair<size_t, size_t>> JsonObjects(const std::string& json)
    {
        std::vector<std::pair<size_t, size_t>> objects;
        bool inString = false;
        bool escaped = false;
        int depth = 0;
        size_t start = 0;
        for (size_t index = 0; index < json.size(); ++index)
        {
            const char character = json[index];
            if (inString)
            {
                if (escaped)
                {
                    escaped = false;
                }
                else if (character == '\\')
                {
                    escaped = true;
                }
                else if (character == '"')
                {
                    inString = false;
                }
                continue;
            }
            if (character == '"')
            {
                inString = true;
            }
            else if (character == '{')
            {
                if (depth++ == 0)
                {
                    start = index;
                }
            }
            else if (character == '}' && --depth == 0)
            {
                objects.emplace_back(start, index + 1);
            }
        }
        return objects;
    }

    bool HttpRequest(const wchar_t* method, const std::wstring& path,
        const std::string& body, std::string& response, DWORD& statusCode)
    {
        URL_COMPONENTS url{};
        url.dwStructSize = sizeof(url);
        url.dwSchemeLength = static_cast<DWORD>(-1);
        url.dwHostNameLength = static_cast<DWORD>(-1);
        url.dwUrlPathLength = static_cast<DWORD>(-1);
        url.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(apiBaseUrl.c_str(), 0, 0, &url))
        {
            statusCode = 0;
            response = "Invalid API URL.";
            return false;
        }

        std::wstring host(url.lpszHostName, url.dwHostNameLength);
        HINTERNET session = WinHttpOpen(L"OnlineChat/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session)
        {
            statusCode = 0;
            response = "Could not initialize WinHTTP.";
            return false;
        }
        WinHttpSetTimeouts(session, 5000, 5000, 10000, 10000);
        HINTERNET connection = WinHttpConnect(session, host.c_str(), url.nPort, 0);
        const DWORD flags = url.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET request = connection
            ? WinHttpOpenRequest(connection, method, path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags)
            : nullptr;

        bool succeeded = false;
        statusCode = 0;
        if (request)
        {
            std::wstring headers = L"Accept: application/json\r\n";
            if (!token.empty())
            {
                headers += L"Authorization: Bearer " + token + L"\r\n";
            }
            if (!body.empty())
            {
                headers += L"Content-Type: application/json; charset=utf-8\r\n";
            }
            const std::wstring terminatedHeaders = headers + L"\r\n";
            const BOOL sent = WinHttpSendRequest(request, terminatedHeaders.c_str(),
                static_cast<DWORD>(terminatedHeaders.size()), body.empty()
                    ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
                static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
            if (sent && WinHttpReceiveResponse(request, nullptr))
            {
                DWORD size = sizeof(statusCode);
                WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &size, WINHTTP_NO_HEADER_INDEX);
                DWORD available = 0;
                while (WinHttpQueryDataAvailable(request, &available) && available > 0)
                {
                    const size_t offset = response.size();
                    response.resize(offset + available);
                    DWORD received = 0;
                    if (!WinHttpReadData(request, response.data() + offset, available, &received))
                    {
                        response.resize(offset);
                        break;
                    }
                    response.resize(offset + received);
                    if (received == 0)
                    {
                        break;
                    }
                }
                succeeded = statusCode >= 200 && statusCode < 300;
            }
            WinHttpCloseHandle(request);
        }
        if (connection)
        {
            WinHttpCloseHandle(connection);
        }
        WinHttpCloseHandle(session);
        if (statusCode == 0 && response.empty())
        {
            response = "Could not connect to the chat server.";
        }
        return succeeded;
    }

    void ShowApiError(const std::string& response, DWORD statusCode)
    {
        std::wstring message = Utf8ToWide(response);
        if (message.empty())
        {
            message = L"Tidak dapat terhubung ke server. Pastikan URL server dan koneksi jaringan benar.";
        }
        std::wstring title = L"OnlineChat";
        if (statusCode != 0)
        {
            title += L" (HTTP " + std::to_wstring(statusCode) + L")";
        }
        MessageBoxW(mainWindow, message.c_str(), title.c_str(), MB_OK | MB_ICONWARNING);
    }

    HWND CreateControl(const wchar_t* className, const wchar_t* text, DWORD style,
        int id, int x, int y, int width, int height)
    {
        HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, className, text,
            WS_CHILD | WS_VISIBLE | style, x, y, width, height,
            mainWindow, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
        if (control)
        {
            SendMessageW(control, WM_SETFONT,
                reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        }
        return control;
    }

    void HideControls()
    {
        for (HWND control : controls)
        {
            if (control)
            {
                DestroyWindow(control);
            }
        }
        ZeroMemory(controls, sizeof(controls));
    }

    void CreateLoginScreen()
    {
        HideControls();
        authenticated = false;
        controls[0] = CreateControl(L"STATIC", L"OnlineChat", SS_CENTER, 0, 40, 35, 360, 42);
        controls[1] = CreateControl(L"STATIC", L"Email", 0, 0, 70, 105, 110, 24);
        controls[2] = CreateControl(L"EDIT", L"", ES_AUTOHSCROLL, IdEmail, 180, 100, 230, 28);
        controls[3] = CreateControl(L"STATIC", L"Password", 0, 0, 70, 145, 110, 24);
        controls[4] = CreateControl(L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL,
            IdPassword, 180, 140, 230, 28);
        controls[5] = CreateControl(L"STATIC", L"Nama akun", 0, 0, 70, 185, 110, 24);
        controls[6] = CreateControl(L"EDIT", L"", ES_AUTOHSCROLL, IdDisplayName, 180, 180, 230, 28);
        controls[7] = CreateControl(L"STATIC", L"Username", 0, 0, 70, 225, 110, 24);
        controls[8] = CreateControl(L"EDIT", L"", ES_AUTOHSCROLL, IdUsername, 180, 220, 230, 28);
        controls[9] = CreateControl(L"BUTTON", L"Login", BS_PUSHBUTTON, IdLogin, 180, 270, 110, 34);
        controls[10] = CreateControl(L"BUTTON", L"Registrasi", BS_PUSHBUTTON, IdRegister, 300, 270, 110, 34);
        SetWindowTextW(controls[0], L"OnlineChat - Login atau buat akun baru");
    }

    void RefreshConversations();

    void CreateChatScreen()
    {
        HideControls();
        authenticated = true;
        controls[0] = CreateControl(L"STATIC", currentUser.displayName.c_str(), 0, 0, 12, 10, 286, 24);
        controls[1] = CreateControl(L"BUTTON", L"Keluar", BS_PUSHBUTTON, IdLogout, 215, 38, 80, 26);
        controls[2] = CreateControl(L"STATIC", L"Edit profil", 0, 0, 12, 40, 80, 24);
        controls[3] = CreateControl(L"EDIT", currentUser.displayName.c_str(), ES_AUTOHSCROLL, IdDisplayName, 12, 66, 285, 26);
        controls[4] = CreateControl(L"EDIT", currentUser.username.c_str(), ES_AUTOHSCROLL, IdUsername, 12, 96, 285, 26);
        controls[5] = CreateControl(L"BUTTON", L"Simpan profil", BS_PUSHBUTTON, IdProfile, 12, 126, 130, 28);
        controls[6] = CreateControl(L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL, IdCurrentPassword, 12, 162, 285, 26);
        controls[7] = CreateControl(L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL, IdNewPassword, 12, 192, 285, 26);
        controls[8] = CreateControl(L"BUTTON", L"Ubah password", BS_PUSHBUTTON, IdChangePassword, 12, 222, 130, 28);
        controls[9] = CreateControl(L"STATIC", L"Cari username", 0, 0, 12, 264, 120, 22);
        controls[10] = CreateControl(L"EDIT", L"", ES_AUTOHSCROLL, IdSearch, 12, 286, 195, 26);
        controls[11] = CreateControl(L"BUTTON", L"Cari", BS_PUSHBUTTON, IdSearchButton, 213, 286, 84, 26);
        controls[12] = CreateControl(L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL, IdSearchResults, 12, 316, 285, 86);
        controls[13] = CreateControl(L"BUTTON", L"Mulai obrolan", BS_PUSHBUTTON, IdStartConversation, 12, 406, 145, 28);
        controls[14] = CreateControl(L"STATIC", L"Obrolan", 0, 0, 12, 442, 100, 20);
        controls[15] = CreateControl(L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL, IdConversations, 12, 464, 285, 250);
        controls[16] = CreateControl(L"STATIC", L"Pilih obrolan untuk mulai", 0, 0, 320, 12, 540, 32);
        controls[17] = CreateControl(L"EDIT", L"", ES_AUTOHSCROLL, IdMessage, 320, 0, 470, 36);
        controls[18] = CreateControl(L"BUTTON", L"Kirim", BS_PUSHBUTTON, IdSend, 0, 0, 85, 36);
        SendMessageW(controls[6], EM_SETCUEBANNER, TRUE,
            reinterpret_cast<LPARAM>(L"Password saat ini"));
        SendMessageW(controls[7], EM_SETCUEBANNER, TRUE,
            reinterpret_cast<LPARAM>(L"Password baru"));

        RECT client{};
        GetClientRect(mainWindow, &client);
        SendMessageW(mainWindow, WM_SIZE, 0, MAKELPARAM(client.right, client.bottom));
        RefreshConversations();
        SetTimer(mainWindow, RefreshTimer, 5000, nullptr);
    }

    void LayoutChatScreen()
    {
        RECT client{};
        GetClientRect(mainWindow, &client);
        const int width = client.right;
        const int height = client.bottom;
        const int sidebarWidth = 310;
        MoveWindow(controls[15], 12, 464, sidebarWidth - 24,
            max(90, height - 476), TRUE);
        MoveWindow(controls[16], sidebarWidth + 12, 12, width - sidebarWidth - 24, 32, TRUE);
        MoveWindow(controls[17], sidebarWidth + 12, height - 50,
            max(100, width - sidebarWidth - 110), 36, TRUE);
        MoveWindow(controls[18], width - 90, height - 50, 78, 36, TRUE);
    }

    void RefreshConversations()
    {
        if (!authenticated)
        {
            return;
        }
        std::string response;
        DWORD status = 0;
        if (!HttpRequest(L"GET", L"/api/conversations", {}, response, status))
        {
            return;
        }

        conversations.clear();
        SendMessageW(controls[15], LB_RESETCONTENT, 0, 0);
        for (const auto& [start, end] : JsonObjects(response))
        {
            const std::string object = response.substr(start, end - start);
            Conversation conversation;
            conversation.id = JsonString(object, "id");
            conversation.other.displayName = JsonString(object, "displayName");
            conversation.other.username = JsonString(object, "username");
            if (conversation.other.displayName.empty())
            {
                conversation.other.displayName = JsonString(object, "displayName", object.find("\"otherUser\""));
            }
            if (conversation.other.username.empty())
            {
                conversation.other.username = JsonString(object, "username", object.find("\"otherUser\""));
            }
            conversation.other.id = JsonString(object, "id", object.find("\"otherUser\""));
            if (conversation.id.empty() || conversation.other.username.empty())
            {
                continue;
            }
            const std::wstring label = conversation.other.displayName + L"  (@" +
                conversation.other.username + L")";
            SendMessageW(controls[15], LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            conversations.push_back(std::move(conversation));
        }

        if (!activeConversationId.empty())
        {
            for (size_t index = 0; index < conversations.size(); ++index)
            {
                if (conversations[index].id == activeConversationId)
                {
                    SendMessageW(controls[15], LB_SETCURSEL, index, 0);
                    break;
                }
            }
        }
    }

    void LoadMessages()
    {
        if (activeConversationId.empty())
        {
            return;
        }
        std::string response;
        DWORD status = 0;
        const std::wstring path = L"/api/conversations/" + activeConversationId + L"/messages?limit=100";
        if (!HttpRequest(L"GET", path, {}, response, status))
        {
            ShowApiError(response, status);
            return;
        }

        messages.clear();
        for (const auto& [start, end] : JsonObjects(response))
        {
            const std::string object = response.substr(start, end - start);
            Message message;
            message.senderId = JsonString(object, "senderId");
            message.senderName = JsonString(object, "senderDisplayName");
            message.text = JsonString(object, "text");
            message.sentAt = JsonString(object, "sentAtUtc");
            if (!message.text.empty())
            {
                messages.push_back(std::move(message));
            }
        }
        messageScrollOffset = 0;
        InvalidateRect(mainWindow, nullptr, TRUE);
    }

    void SearchUsers()
    {
        const std::wstring query = ReadText(GetDlgItem(mainWindow, IdSearch));
        if (query.empty())
        {
            MessageBoxW(mainWindow, L"Ketik username yang ingin dicari.", L"OnlineChat", MB_OK);
            return;
        }
        std::string response;
        DWORD status = 0;
        if (!HttpRequest(L"GET", L"/api/users/search?username=" + UrlEncode(query), {}, response, status))
        {
            ShowApiError(response, status);
            return;
        }

        searchResults.clear();
        SendMessageW(controls[12], LB_RESETCONTENT, 0, 0);
        for (const auto& [start, end] : JsonObjects(response))
        {
            const std::string object = response.substr(start, end - start);
            User user{
                JsonString(object, "id"),
                JsonString(object, "displayName"),
                JsonString(object, "username")
            };
            if (user.id.empty() || user.username.empty())
            {
                continue;
            }
            const std::wstring label = user.displayName + L"  (@" + user.username + L")";
            SendMessageW(controls[12], LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            searchResults.push_back(std::move(user));
        }
        if (searchResults.empty())
        {
            MessageBoxW(mainWindow, L"Tidak ada pengguna dengan username tersebut.", L"OnlineChat", MB_OK);
        }
        else
        {
            SendMessageW(controls[12], LB_SETCURSEL, 0, 0);
        }
    }

    void StartConversation()
    {
        const LRESULT selected = SendMessageW(controls[12], LB_GETCURSEL, 0, 0);
        if (selected == LB_ERR || static_cast<size_t>(selected) >= searchResults.size())
        {
            MessageBoxW(mainWindow, L"Pilih pengguna dari hasil pencarian terlebih dahulu.", L"OnlineChat", MB_OK);
            return;
        }

        const std::string body = "{\"username\":\"" +
            JsonEscape(searchResults[static_cast<size_t>(selected)].username) + "\"}";
        std::string response;
        DWORD status = 0;
        if (!HttpRequest(L"POST", L"/api/conversations", body, response, status))
        {
            ShowApiError(response, status);
            return;
        }
        activeConversationId = JsonString(response, "id");
        activeConversationTitle = searchResults[static_cast<size_t>(selected)].displayName;
        SetWindowTextW(controls[16], activeConversationTitle.c_str());
        RefreshConversations();
        LoadMessages();
        InvalidateRect(mainWindow, nullptr, TRUE);
    }

    void SendChatMessage()
    {
        if (activeConversationId.empty())
        {
            MessageBoxW(mainWindow, L"Pilih atau buat obrolan terlebih dahulu.", L"OnlineChat", MB_OK);
            return;
        }
        const std::wstring text = ReadText(GetDlgItem(mainWindow, IdMessage));
        if (text.empty())
        {
            return;
        }
        const std::string body = "{\"text\":\"" + JsonEscape(text) + "\"}";
        std::string response;
        DWORD status = 0;
        const std::wstring path = L"/api/conversations/" + activeConversationId + L"/messages";
        if (!HttpRequest(L"POST", path, body, response, status))
        {
            ShowApiError(response, status);
            return;
        }
        SetWindowTextW(GetDlgItem(mainWindow, IdMessage), L"");
        LoadMessages();
    }

    void SaveProfile()
    {
        const std::wstring displayName = ReadText(GetDlgItem(mainWindow, IdDisplayName));
        const std::wstring username = ReadText(GetDlgItem(mainWindow, IdUsername));
        const std::string body = "{\"displayName\":\"" + JsonEscape(displayName) +
            "\",\"username\":\"" + JsonEscape(username) + "\"}";
        std::string response;
        DWORD status = 0;
        if (!HttpRequest(L"PUT", L"/api/users/me", body, response, status))
        {
            ShowApiError(response, status);
            return;
        }
        currentUser.displayName = displayName;
        currentUser.username = username;
        SetWindowTextW(controls[0], currentUser.displayName.c_str());
        MessageBoxW(mainWindow, L"Profil berhasil diperbarui.", L"OnlineChat", MB_OK | MB_ICONINFORMATION);
    }

    void ChangePassword()
    {
        const std::wstring currentPassword = ReadText(GetDlgItem(mainWindow, IdCurrentPassword));
        const std::wstring newPassword = ReadText(GetDlgItem(mainWindow, IdNewPassword));
        const std::string body = "{\"currentPassword\":\"" + JsonEscape(currentPassword) +
            "\",\"newPassword\":\"" + JsonEscape(newPassword) + "\"}";
        std::string response;
        DWORD status = 0;
        if (!HttpRequest(L"PUT", L"/api/users/me/password", body, response, status))
        {
            ShowApiError(response, status);
            return;
        }
        SetWindowTextW(GetDlgItem(mainWindow, IdCurrentPassword), L"");
        SetWindowTextW(GetDlgItem(mainWindow, IdNewPassword), L"");
        MessageBoxW(mainWindow, L"Password berhasil diubah.", L"OnlineChat", MB_OK | MB_ICONINFORMATION);
    }

    void Authenticate(bool registerAccount)
    {
        const std::wstring email = ReadText(GetDlgItem(mainWindow, IdEmail));
        const std::wstring password = ReadText(GetDlgItem(mainWindow, IdPassword));
        const std::wstring displayName = ReadText(GetDlgItem(mainWindow, IdDisplayName));
        const std::wstring username = ReadText(GetDlgItem(mainWindow, IdUsername));
        if (email.empty() || password.empty() ||
            (registerAccount && (displayName.empty() || username.empty())))
        {
            MessageBoxW(mainWindow, L"Lengkapi semua kolom yang diperlukan.", L"OnlineChat", MB_OK);
            return;
        }

        std::string body;
        if (registerAccount)
        {
            body = "{\"email\":\"" + JsonEscape(email) + "\",\"displayName\":\"" +
                JsonEscape(displayName) + "\",\"username\":\"" + JsonEscape(username) +
                "\",\"password\":\"" + JsonEscape(password) + "\"}";
        }
        else
        {
            body = "{\"email\":\"" + JsonEscape(email) + "\",\"password\":\"" +
                JsonEscape(password) + "\"}";
        }
        std::string response;
        DWORD status = 0;
        if (!HttpRequest(L"POST", registerAccount ? L"/api/auth/register" : L"/api/auth/login",
            body, response, status))
        {
            ShowApiError(response, status);
            return;
        }

        token = JsonString(response, "token");
        const size_t userObject = response.find("\"user\"");
        currentUser.id = JsonString(response, "id", userObject);
        currentUser.displayName = JsonString(response, "displayName", userObject);
        currentUser.username = JsonString(response, "username", userObject);
        if (token.empty() || currentUser.id.empty())
        {
            MessageBoxW(mainWindow, L"Respons server tidak lengkap.", L"OnlineChat", MB_OK | MB_ICONERROR);
            return;
        }
        CreateChatScreen();
    }

    void DrawMessages(HDC dc, const RECT& client)
    {
        const int left = 326;
        const int right = client.right - 15;
        const int top = 52;
        const int bottom = client.bottom - 60;
        RECT background{ left, top, right, bottom };
        HBRUSH backgroundBrush = CreateSolidBrush(RGB(238, 241, 243));
        FillRect(dc, &background, backgroundBrush);
        DeleteObject(backgroundBrush);

        int y = bottom - 8;
        for (int index = static_cast<int>(messages.size()) - 1 - messageScrollOffset;
            index >= 0; --index)
        {
            const auto& message = messages[static_cast<size_t>(index)];
            const bool sentByMe = message.senderId == currentUser.id;
            const int bubbleWidth = max(150, min((right - left) * 3 / 5, 440));
            const int x = sentByMe ? right - bubbleWidth - 12 : left + 12;
            RECT measure{ 0, 0, bubbleWidth - 24, 0 };
            DrawTextW(dc, message.text.c_str(), -1, &measure,
                DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            const int textHeight = max(20, measure.bottom - measure.top);
            const int bubbleHeight = textHeight + 38;
            const int bubbleTop = y - bubbleHeight;
            if (bubbleTop < top)
            {
                break;
            }

            RECT bubble{ x, bubbleTop, x + bubbleWidth, y };
            HBRUSH brush = CreateSolidBrush(sentByMe ? RGB(206, 239, 214) : RGB(255, 255, 255));
            HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(dc, brush));
            HPEN pen = CreatePen(PS_SOLID, 1, sentByMe ? RGB(184, 222, 194) : RGB(225, 228, 230));
            HPEN oldPen = static_cast<HPEN>(SelectObject(dc, pen));
            RoundRect(dc, bubble.left, bubble.top, bubble.right, bubble.bottom, 16, 16);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(brush);
            DeleteObject(pen);

            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(45, 55, 60));
            RECT textRect{ x + 12, bubbleTop + 8, x + bubbleWidth - 12, bubbleTop + 8 + textHeight };
            DrawTextW(dc, message.text.c_str(), -1, &textRect, DT_WORDBREAK | DT_NOPREFIX);
            const std::wstring sender = sentByMe ? L"Anda" : message.senderName;
            const std::wstring timestamp = message.sentAt.size() >= 16
                ? message.sentAt.substr(11, 5)
                : message.sentAt;
            const std::wstring footer = timestamp.empty() ? sender : sender + L"  " + timestamp;
            RECT senderRect{ x + 12, y - 22, x + bubbleWidth - 12, y - 5 };
            DrawTextW(dc, footer.c_str(), -1, &senderRect, DT_SINGLELINE | DT_RIGHT | DT_NOPREFIX);
            y = bubbleTop - 8;
        }
    }
}

ATOM MyRegisterClass(HINSTANCE hInstance);
BOOL InitInstance(HINSTANCE, int);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_ONLINECHAT, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    wchar_t configuredUrl[512]{};
    const DWORD urlLength = GetEnvironmentVariableW(L"ONLINECHAT_API_URL", configuredUrl, 512);
    if (urlLength > 0 && urlLength < 512)
    {
        apiBaseUrl = configuredUrl;
    }

    if (!InitInstance(hInstance, nCmdShow))
    {
        return FALSE;
    }

    HACCEL hAccelTable = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDC_ONLINECHAT));
    MSG message{};
    while (GetMessage(&message, nullptr, 0, 0))
    {
        if (!TranslateAccelerator(message.hwnd, hAccelTable, &message))
        {
            TranslateMessage(&message);
            DispatchMessage(&message);
        }
    }
    return static_cast<int>(message.wParam);
}

ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = hInstance;
    windowClass.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ONLINECHAT));
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.lpszMenuName = MAKEINTRESOURCEW(IDC_ONLINECHAT);
    windowClass.lpszClassName = szWindowClass;
    windowClass.hIconSm = LoadIcon(windowClass.hInstance, MAKEINTRESOURCE(IDI_SMALL));
    return RegisterClassExW(&windowClass);
}

BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
    hInst = hInstance;
    mainWindow = CreateWindowW(szWindowClass, szTitle, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, 0, 1000, 760, nullptr, nullptr, hInstance, nullptr);
    if (!mainWindow)
    {
        return FALSE;
    }

    ShowWindow(mainWindow, nCmdShow);
    UpdateWindow(mainWindow);
    CreateLoginScreen();
    return TRUE;
}

LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDM_ABOUT:
            DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), window, About);
            return 0;
        case IDM_EXIT:
            DestroyWindow(window);
            return 0;
        case IdLogin:
            Authenticate(false);
            return 0;
        case IdRegister:
            Authenticate(true);
            return 0;
        case IdProfile:
            SaveProfile();
            return 0;
        case IdChangePassword:
            ChangePassword();
            return 0;
        case IdSearchButton:
            SearchUsers();
            return 0;
        case IdStartConversation:
            StartConversation();
            return 0;
        case IdSend:
            SendChatMessage();
            return 0;
        case IdLogout:
            token.clear();
            currentUser = {};
            activeConversationId.clear();
            messages.clear();
            KillTimer(window, RefreshTimer);
            CreateLoginScreen();
            return 0;
        case IdConversations:
            if (HIWORD(wParam) == LBN_SELCHANGE)
            {
                const LRESULT selected = SendMessageW(controls[15], LB_GETCURSEL, 0, 0);
                if (selected != LB_ERR && static_cast<size_t>(selected) < conversations.size())
                {
                    const Conversation& conversation = conversations[static_cast<size_t>(selected)];
                    activeConversationId = conversation.id;
                    activeConversationTitle = conversation.other.displayName;
                    SetWindowTextW(controls[16], activeConversationTitle.c_str());
                    LoadMessages();
                }
            }
            return 0;
        case IdMessage:
            if (HIWORD(wParam) == EN_MAXTEXT)
            {
                return 0;
            }
            break;
        }
        break;
    case WM_SIZE:
        if (authenticated)
        {
            LayoutChatScreen();
        }
        return 0;
    case WM_TIMER:
        if (wParam == RefreshTimer && authenticated)
        {
            RefreshConversations();
            if (!activeConversationId.empty())
            {
                LoadMessages();
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (authenticated && !messages.empty())
        {
            const int scrollStep = GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 3 : -3;
            messageScrollOffset = max(0, min(
                static_cast<int>(messages.size()) - 1,
                messageScrollOffset + scrollStep));
            InvalidateRect(window, nullptr, TRUE);
        }
        return 0;
    case WM_PAINT:
    {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        if (authenticated)
        {
            RECT client{};
            GetClientRect(window, &client);
            DrawMessages(dc, client);
        }
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(window, RefreshTimer);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(window, message, wParam, lParam);
}

INT_PTR CALLBACK About(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    switch (message)
    {
    case WM_INITDIALOG:
        return static_cast<INT_PTR>(TRUE);
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(dialog, LOWORD(wParam));
            return static_cast<INT_PTR>(TRUE);
        }
        break;
    }
    return static_cast<INT_PTR>(FALSE);
}
