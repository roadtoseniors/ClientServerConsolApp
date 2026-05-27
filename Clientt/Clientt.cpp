#include <iostream>
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <vector>
#include <string>
#include <cstring>
#include <sstream>
#pragma comment(lib, "ws2_32.lib")

using namespace std;

const char SERVER_IP[] = "10.37.216.236";
const short SERVER_PORT_NUM = 1234;
const short BUF_SIZE = 8192;

enum Command {
    CMD_TEXT = 1,
    CMD_SEND_FILE,
    CMD_GET_FILE,
    CMD_VIEW_HISTORY,
    CMD_EXIT
};

// ============================================================
// Вспомогательные функции надёжной передачи данных
// ============================================================

bool sendAll(SOCKET sock, const char* data, int len) {
    int sent = 0;
    while (sent < len) {
        int r = send(sock, data + sent, len - sent, 0);
        if (r <= 0) return false;
        sent += r;
    }
    return true;
}

bool recvAll(SOCKET sock, char* data, int len) {
    int received = 0;
    while (received < len) {
        int r = recv(sock, data + received, len - received, 0);
        if (r <= 0) return false;
        received += r;
    }
    return true;
}

bool sendString(SOCKET sock, const string& s) {
    int len = (int)s.size();
    if (!sendAll(sock, (char*)&len, sizeof(int))) return false;
    if (len > 0 && !sendAll(sock, s.c_str(), len)) return false;
    return true;
}

bool recvString(SOCKET sock, string& s) {
    int len = 0;
    if (!recvAll(sock, (char*)&len, sizeof(int))) return false;
    if (len < 0 || len > BUF_SIZE) return false;
    s.resize(len);
    if (len > 0 && !recvAll(sock, &s[0], len)) return false;
    return true;
}

// ============================================================

void showHelp() {
    cout << "\n============================================================" << endl;
    cout << "ДОСТУПНЫЕ КОМАНДЫ:" << endl;
    cout << "============================================================" << endl;
    cout << "  /msg <текст>     - Отправить текстовое сообщение" << endl;
    cout << "  /send <файл>     - Отправить файл на сервер" << endl;
    cout << "  /get <файл>      - Скачать файл с сервера" << endl;
    cout << "  /history         - Показать историю переписки" << endl;
    cout << "  /help            - Показать эту справку" << endl;
    cout << "  /exit            - Выйти из программы" << endl;
    cout << "============================================================" << endl;
}

bool sendFileToServer(SOCKET sock, const string& filename) {
    HANDLE hFile = CreateFileA(
        filename.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if (hFile == INVALID_HANDLE_VALUE) {
        cout << "File not found: " << filename << endl;
        return false;
    }

    LARGE_INTEGER fileSize;
    GetFileSizeEx(hFile, &fileSize);
    long long size = fileSize.QuadPart;

    cout << "Sending file: " << filename << " (" << size << " bytes)" << endl;

    if (!sendAll(sock, (char*)&size, sizeof(size))) {
        cout << "Failed to send file size" << endl;
        CloseHandle(hFile);
        return false;
    }

    if (size == 0) {
        CloseHandle(hFile);
        return true;
    }

    vector<char> buffer(BUF_SIZE);
    DWORD bytesRead;
    long long totalSent = 0;

    while (ReadFile(hFile, buffer.data(), BUF_SIZE, &bytesRead, NULL) && bytesRead > 0) {
        if (!sendAll(sock, buffer.data(), (int)bytesRead)) {
            cout << "Failed to send file data" << endl;
            CloseHandle(hFile);
            return false;
        }
        totalSent += bytesRead;
        cout << "\rProgress: " << totalSent << "/" << size << " bytes" << flush;
    }
    cout << endl;

    CloseHandle(hFile);
    cout << "File sent successfully!" << endl;
    return true;
}

bool receiveFileFromServer(SOCKET sock, const string& filename) {
    long long fileSize = 0;
    if (!recvAll(sock, (char*)&fileSize, sizeof(fileSize))) {
        cout << "Failed to receive file size" << endl;
        return false;
    }

    if (fileSize == 0) {
        cout << "File not found on server" << endl;
        return false;
    }

    cout << "Receiving file: " << filename << " (" << fileSize << " bytes)" << endl;

    string saveName = "downloaded_" + filename;
    HANDLE hFile = CreateFileA(
        saveName.c_str(),
        GENERIC_WRITE,
        0,
        NULL,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if (hFile == INVALID_HANDLE_VALUE) {
        cout << "Failed to create file: " << saveName << endl;
        return false;
    }

    vector<char> buffer(BUF_SIZE);
    long long totalReceived = 0;
    DWORD written;

    while (totalReceived < fileSize) {
        int toReceive = (int)min((long long)BUF_SIZE, fileSize - totalReceived);

        if (!recvAll(sock, buffer.data(), toReceive)) {
            cout << "Connection lost during file receive" << endl;
            CloseHandle(hFile);
            return false;
        }

        WriteFile(hFile, buffer.data(), toReceive, &written, NULL);
        totalReceived += toReceive;
        cout << "\rProgress: " << totalReceived << "/" << fileSize << " bytes" << flush;
    }
    cout << endl;

    CloseHandle(hFile);
    cout << "File saved as: " << saveName << endl;
    return true;
}

int main() {
    WSADATA wsData;
    int erStat = WSAStartup(MAKEWORD(2, 2), &wsData);
    if (erStat != 0) {
        cout << "WinSock initialization error" << endl;
        return 1;
    }

    SOCKET ClientSock = socket(AF_INET, SOCK_STREAM, 0);
    if (ClientSock == INVALID_SOCKET) {
        cout << "Socket creation error" << endl;
        WSACleanup();
        return 1;
    }

    in_addr ip_to_num;
    inet_pton(AF_INET, SERVER_IP, &ip_to_num);

    sockaddr_in servInfo;
    ZeroMemory(&servInfo, sizeof(servInfo));
    servInfo.sin_family = AF_INET;
    servInfo.sin_addr = ip_to_num;
    servInfo.sin_port = htons(SERVER_PORT_NUM);

    erStat = connect(ClientSock, (sockaddr*)&servInfo, sizeof(servInfo));
    if (erStat != 0) {
        cout << "Connection failed to server " << SERVER_IP << ":" << SERVER_PORT_NUM << endl;
        cout << "Error code: " << WSAGetLastError() << endl;
        closesocket(ClientSock);
        WSACleanup();
        return 1;
    }

    cout << "Connected to server " << SERVER_IP << ":" << SERVER_PORT_NUM << endl;
    cout << "Type /help for commands list" << endl;
    cout << "-----------------------------------------------------------" << endl;

    string input;

    while (true) {
        cout << "\n> ";
        getline(cin, input);

        if (input.empty()) continue;

        string command;
        string argument;

        if (input[0] == '/') {
            size_t spacePos = input.find(' ');
            if (spacePos != string::npos) {
                command = input.substr(0, spacePos);
                argument = input.substr(spacePos + 1);
            }
            else {
                command = input;
                argument = "";
            }
        }

        if (input[0] != '/') {
            // Текст без команды — отправляем как сообщение
            int cmd = CMD_TEXT;
            sendAll(ClientSock, (char*)&cmd, sizeof(int));
            sendString(ClientSock, input);

            string response;
            if (recvString(ClientSock, response)) {
                cout << "Server: " << response << endl;
            }
        }
        else if (command == "/msg") {
            if (argument.empty()) {
                cout << "Usage: /msg <message>" << endl;
                continue;
            }

            int cmd = CMD_TEXT;
            sendAll(ClientSock, (char*)&cmd, sizeof(int));
            sendString(ClientSock, argument);

            cout << "Sent: " << argument << endl;

            string response;
            if (recvString(ClientSock, response)) {
                cout << "Server response: " << response << endl;
            }
        }
        else if (command == "/send") {
            if (argument.empty()) {
                cout << "Usage: /send <filename>" << endl;
                continue;
            }

            int cmd = CMD_SEND_FILE;
            sendAll(ClientSock, (char*)&cmd, sizeof(int));
            sendString(ClientSock, argument);  // сначала имя файла с длиной

            if (sendFileToServer(ClientSock, argument)) {
                string response;
                if (recvString(ClientSock, response)) {
                    cout << "Server: " << response << endl;
                }
            }
        }
        else if (command == "/get") {
            if (argument.empty()) {
                cout << "Usage: /get <filename>" << endl;
                continue;
            }

            int cmd = CMD_GET_FILE;
            sendAll(ClientSock, (char*)&cmd, sizeof(int));
            sendString(ClientSock, argument);  // имя файла с длиной

            receiveFileFromServer(ClientSock, argument);
        }
        else if (command == "/history") {
            int cmd = CMD_VIEW_HISTORY;
            sendAll(ClientSock, (char*)&cmd, sizeof(int));

            string history;
            if (recvString(ClientSock, history)) {
                cout << "\nCHAT HISTORY:\n" << history << endl;
            }
        }
        else if (command == "/help") {
            showHelp();
        }
        else if (command == "/exit") {
            int cmd = CMD_EXIT;
            sendAll(ClientSock, (char*)&cmd, sizeof(int));
            cout << "Disconnecting..." << endl;
            break;
        }
        else {
            cout << "Unknown command: " << command << endl;
            cout << "Type /help for commands list" << endl;
        }
    }

    closesocket(ClientSock);
    WSACleanup();
    cout << "Program finished" << endl;

    return 0;
}
