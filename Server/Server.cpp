#include <iostream>
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <vector>
#include <string>
#include <cstring>
#include <sstream>
#pragma comment(lib, "ws2_32.lib")

using namespace std;

const short PORT_NUM = 1234;
const short BUF_SIZE = 8192;

enum Command {
    CMD_TEXT = 1,
    CMD_SEND_FILE,
    CMD_GET_FILE,
    CMD_VIEW_HISTORY,
    CMD_EXIT
};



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


void saveToHistory(const string& sender, const string& message) {
    HANDLE hFile = CreateFileA(
        "chat_history.txt",
        FILE_APPEND_DATA,
        FILE_SHARE_READ,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (hFile != INVALID_HANDLE_VALUE) {
        string log = "[" + sender + "]: " + message + "\n";
        DWORD written;
        WriteFile(hFile, log.c_str(), log.size(), &written, NULL);
        CloseHandle(hFile);
    }
}

void viewHistory(SOCKET clientSocket) {
    HANDLE hFile = CreateFileA(
        "chat_history.txt",
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if (hFile == INVALID_HANDLE_VALUE) {
        sendString(clientSocket, "History is empty or file not found\n");
        return;
    }

    char buffer[4096];
    DWORD bytesRead;
    string history;

    while (ReadFile(hFile, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
        buffer[bytesRead] = '\0';
        history += buffer;
    }
    CloseHandle(hFile);

    if (history.empty()) history = "History is empty\n";
    sendString(clientSocket, history);
}

bool receiveFile(SOCKET clientSocket, const string& filename) {
    cout << "Waiting for file size..." << endl;

    long long fileSize = 0;
    if (!recvAll(clientSocket, (char*)&fileSize, sizeof(fileSize))) {
        cout << "Failed to receive file size, error=" << WSAGetLastError() << endl;
        return false;
    }

    cout << "File size: " << fileSize << " bytes" << endl;

    if (fileSize < 0) {
        cout << "Invalid file size" << endl;
        return false;
    }

    string fullFilename = "received_" + filename;
    HANDLE hFile = CreateFileA(
        fullFilename.c_str(),
        GENERIC_WRITE,
        0,
        NULL,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if (hFile == INVALID_HANDLE_VALUE) {
        cout << "Failed to create file: " << fullFilename << endl;
        return false;
    }

    if (fileSize == 0) {
        CloseHandle(hFile);
        cout << "File is empty, saved as: " << fullFilename << endl;
        return true;
    }

    vector<char> buffer(BUF_SIZE);
    long long totalReceived = 0;
    DWORD written;

    while (totalReceived < fileSize) {
        int toReceive = (int)min((long long)BUF_SIZE, fileSize - totalReceived);

        if (!recvAll(clientSocket, buffer.data(), toReceive)) {
            cout << "Connection lost during file receive. Error: " << WSAGetLastError() << endl;
            CloseHandle(hFile);
            return false;
        }

        WriteFile(hFile, buffer.data(), toReceive, &written, NULL);
        totalReceived += toReceive;
        cout << "Progress: " << totalReceived << "/" << fileSize << " bytes\r" << flush;
    }
    cout << endl;

    CloseHandle(hFile);
    cout << "File saved as: " << fullFilename << endl;
    return true;
}

bool sendFile(SOCKET clientSocket, const string& filename) {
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
        cout << "File not found on server: " << filename << endl;
        long long zero = 0;
        sendAll(clientSocket, (char*)&zero, sizeof(zero));
        return false;
    }

    LARGE_INTEGER fileSize;
    GetFileSizeEx(hFile, &fileSize);
    long long size = fileSize.QuadPart;

    cout << "Sending file: " << filename << ", size: " << size << " bytes" << endl;

    if (!sendAll(clientSocket, (char*)&size, sizeof(size))) {
        cout << "Failed to send file size. Error: " << WSAGetLastError() << endl;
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
        if (!sendAll(clientSocket, buffer.data(), (int)bytesRead)) {
            cout << "Failed to send file data. Error: " << WSAGetLastError() << endl;
            CloseHandle(hFile);
            return false;
        }
        totalSent += bytesRead;
        cout << "Progress: " << totalSent << "/" << size << " bytes sent\r" << flush;
    }
    cout << endl;

    CloseHandle(hFile);
    cout << "File sent successfully!" << endl;
    return totalSent == size;
}

int main() {
    WSADATA wsData;
    int erStat = WSAStartup(MAKEWORD(2, 2), &wsData);
    if (erStat != 0) {
        cout << "WinSock initialization error" << endl;
        return 1;
    }
    cout << "WinSock initialized" << endl;

    SOCKET ServSock = socket(AF_INET, SOCK_STREAM, 0);
    if (ServSock == INVALID_SOCKET) {
        cout << "Socket creation error" << endl;
        WSACleanup();
        return 1;
    }
    cout << "Server socket created" << endl;

    in_addr ip_to_num;
    inet_pton(AF_INET, "0.0.0.0", &ip_to_num);

    sockaddr_in servInfo;
    ZeroMemory(&servInfo, sizeof(servInfo));
    servInfo.sin_family = AF_INET;
    servInfo.sin_addr = ip_to_num;
    servInfo.sin_port = htons(PORT_NUM);

    erStat = bind(ServSock, (sockaddr*)&servInfo, sizeof(servInfo));
    if (erStat != 0) {
        cout << "Bind error" << endl;
        closesocket(ServSock);
        WSACleanup();
        return 1;
    }
    cout << "Socket bound to port " << PORT_NUM << endl;

    erStat = listen(ServSock, SOMAXCONN);
    if (erStat != 0) {
        cout << "Listen error" << endl;
        closesocket(ServSock);
        WSACleanup();
        return 1;
    }
    cout << "Listening on port " << PORT_NUM << endl;
    cout << "Waiting for client connection..." << endl;

    sockaddr_in clientInfo;
    ZeroMemory(&clientInfo, sizeof(clientInfo));
    int clientInfo_size = sizeof(clientInfo);
    SOCKET ClientConn = accept(ServSock, (sockaddr*)&clientInfo, &clientInfo_size);
    if (ClientConn == INVALID_SOCKET) {
        cout << "Accept error" << endl;
        closesocket(ServSock);
        WSACleanup();
        return 1;
    }

    char clientIP[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &(clientInfo.sin_addr), clientIP, INET_ADDRSTRLEN);
    cout << "Client connected from IP: " << clientIP << endl;
    cout << "============================================================" << endl;

    while (true) {
        int cmd = 0;
        if (!recvAll(ClientConn, (char*)&cmd, sizeof(int))) {
            cout << "Client disconnected" << endl;
            break;
        }

        switch (cmd) {
        case CMD_TEXT: {
            string msg;
            if (recvString(ClientConn, msg)) {
                cout << "Client: " << msg << endl;
                saveToHistory("Client", msg);

                string response = "Server received: " + msg;
                sendString(ClientConn, response);
            }
            break;
        }

        case CMD_SEND_FILE: {
            string filename;
            if (!recvString(ClientConn, filename)) break;

            cout << "Receiving file: " << filename << endl;
            bool success = receiveFile(ClientConn, filename);

            if (success) {
                sendString(ClientConn, "File received successfully\n");
                saveToHistory("System", "File received: " + filename);
            }
            else {
                sendString(ClientConn, "File receive failed\n");
            }
            break;
        }

        case CMD_GET_FILE: {
            string filename;
            if (!recvString(ClientConn, filename)) break;

            cout << "Client requests file: " << filename << endl;
            sendFile(ClientConn, filename);
            saveToHistory("System", "File sent: " + filename);
            break;
        }

        case CMD_VIEW_HISTORY: {
            viewHistory(ClientConn);
            break;
        }

        case CMD_EXIT: {
            cout << "Client disconnected by command" << endl;
            closesocket(ClientConn);
            closesocket(ServSock);
            WSACleanup();
            return 0;
        }

        default: {
            cout << "Unknown command: " << cmd << endl;
            break;
        }
        }
    }

    closesocket(ClientConn);
    closesocket(ServSock);
    WSACleanup();
    return 0;
}