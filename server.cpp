#include <WinSock2.h>		// windows 소켓 전용 함수 선언.
#include <WS2tcpip.h>		// 숫자 IP를 문자열로 변환, 도메인 이름을 IP로 바꿔 주는 등의 보조기능을 위해 선언
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <mutex>
#include <algorithm>
#include <set>
#include <sstream>
#include <map>              // 소켓과 닉네임을 같이 저장하기 위해 선언.
#pragma comment(lib, "ws2_32.lib")      // ws2_32.lib을 열어서 실제 구현과 연결해줌.

using namespace std;

const int PORT = 9000;              // 서버와 클라이언트가 사용할 사전에 약속한 포트번호

map<SOCKET, string> clients;             // 접속 중인 클라이언트 소켓 목록
mutex clientsMutex;                 // clients를 한 번에 한 스레드만 사용하도록 잠그는 용도

// 접속자 전체에게 msg를 보내는 함수
void broadcast(const string& msg, SOCKET sender) {
    string data = msg + "\n";
    lock_guard<mutex> lock(clientsMutex);               // 잠금. 함수가 끝나면 자동으로 풀린다.
    for (auto& p : clients) {
        if (p.first == sender) continue;
        send(p.first, data.c_str(), (int)data.size(), 0);       // 목록의 모든 소켓에 같은 메시지를 보낸다.
    }
}

// 접속되어 있는 클라이언트들을 알려주는 함수.
string makeUserList() {
    lock_guard<mutex> lock(clientsMutex);               // clients를 읽는 동안 다른 스레드가 고치지 못하게 잠근다.
    string result = "    [서버] 접속자 (" + to_string(clients.size()) + "명): ";
    bool first = true;
    for (auto& p : clients) {                           // p.second가 닉네임
        if (!first) result += ", ";                     // 첫 번째 이름 앞에는 쉼표를 붙이지 않는다.
        result += p.second;
        first = false;
    }
    return result;
}

// "/w 닉네임1,닉네임2 내용"을 처리하는 함수. args는 "/w " 뒤의 문자열이다.
void whisper(const string& senderNick, SOCKET sender, const string& args) {
    string usage = "    [서버] 사용법: /w 닉네임1,닉네임2 내용\n";
    size_t sp = args.find(' ');                         // 닉네임 목록과 내용을 나누는 첫 번째 공백
    if (sp == string::npos || sp == 0 || sp + 1 >= args.size()) {    // 공백이 없거나, 닉네임이 비었거나, 내용이 비었다.
        send(sender, usage.c_str(), (int)usage.size(), 0);
        return;
    }
    string targetPart = args.substr(0, sp);             // 예: "영희,철수"
    string text = args.substr(sp + 1);                  // 보낼 내용

    set<string> targets;                                // 받는 사람 목록 (set은 같은 이름을 한 번만 저장한다.)
    stringstream ss(targetPart);
    string name;
    while (getline(ss, name, ',')) {                    // 쉼표를 기준으로 한 이름씩 꺼낸다.
        if (!name.empty()) targets.insert(name);
    }

    string out = "[귓속말] " + senderNick + ": " + text + "\n";
    string missing;                                     // 보내지 못한 닉네임을 모은다.
    {
        lock_guard<mutex> lock(clientsMutex);           // clients를 읽는 동안 잠근다.
        for (const string& t : targets) {
            bool found = false;
            for (auto& p : clients) {
                if (p.second == t && p.first != sender) {          // 닉네임이 같고, 나 자신이 아니면
                    send(p.first, out.c_str(), (int)out.size(), 0);
                    found = true;
                    break;
                }
            }
            if (!found) {
                if (!missing.empty()) missing += ", ";
                missing += t;
            }
        }
    }
    if (!missing.empty()) {                             // 보내지 못한 사람이 있으면 보낸 사람에게만 알린다.
        string err = "    [서버] 보낼 수 없음(접속 중이 아니거나 본인): " + missing + "\n";
        send(sender, err.c_str(), (int)err.size(), 0);
    }
}

// 접속한 클라이언트 한 명과의 통신을 전담하는 함수.
// 클라이언트마다 따로 실행해야 서버가 여러 명을 동시에 처리할 수 있어서 main에서 분리했다.
void handleClient(SOCKET clientSock) {
    char buf[1024];
    string pending;                                     // 아직 \n을 못 만난 데이터를 모아 두는 버퍼
    string nick;                                        // 닉네임 (처음 받은 한 줄)
    bool gotNick = false;                               // 닉네임을 받았는지

    while (true) {                                     // 연결이 끝나거나 오류가 날 때까지 반복
        int n = recv(clientSock, buf, sizeof(buf), 0); // 데이터가 올 때까지 기다렸다가 buf에 받는다.
        if (n > 0) {
            pending.append(buf, n);                    // 받은 n바이트를 버퍼 뒤에 이어 붙인다.

            size_t pos;
            while ((pos = pending.find('\n')) != string::npos) {   // \n이 있는 동안 한 줄씩 꺼낸다.
                string line = pending.substr(0, pos);              // \n 앞까지가 메시지 하나
                pending.erase(0, pos + 1);                         // 꺼낸 부분(\n 포함)을 버퍼에서 지운다.
                if (line.empty()) continue;

                if (!gotNick) {                                    // 첫 번째 줄은 닉네임으로 사용한다.
                    nick = line;
                    gotNick = true;
                    {   // 닉네임을 받았으므로 목록에 등록한다. (이때부터 다른 사람의 메시지를 받는다.)
                        lock_guard<mutex> lock(clientsMutex);
                        clients[clientSock] = nick;
                    }
                    cout << "[서버] 닉네임 등록: " << nick << endl;
                    broadcast("    [서버] " + nick + "님이 입장했습니다.", clientSock);
                }
                else if (line == "/list") {
                    string reply = makeUserList() + "\n";
                    send(clientSock, reply.c_str(), (int)reply.size(), 0);
                }
                else if (line == "/w" || line.rfind("/w ", 0) == 0) {
                    string wline;
                    if (line.size() > 3) wline = line.substr(3);        // \w 뒷부분만 꺼낸다.
                    whisper(nick, clientSock, wline);
                }
                else {
                    cout << "[서버] 수신 (" << nick << "): " << line << endl;
                    broadcast("[" + nick + "] " + line, clientSock);        // 닉네임을 붙여 접속자 전체에게 전달한다.
                }
            }
        }
        else if (n == 0) {                             // 0이면 상대가 정상적으로 연결을 닫은 것
            cout << "[서버] " << nick << " 연결을 닫음" << endl;
            break;
        }
        else {                                         // 음수(SOCKET_ERROR)면 오류. 예: 10054(상대가 강제 종료)
            cerr << "recv 실패, 오류 번호: " << WSAGetLastError() << endl;
            break;
        }
    }

    if (gotNick) {                                     // 닉네임을 등록한 클라이언트만 목록에서 빼고 퇴장 알림을 보낸다.
        {   // 나가는 클라이언트를 목록에서 뺀다.
            lock_guard<mutex> lock(clientsMutex);
            clients.erase(clientSock);
        }
        broadcast("    [서버] " + nick + "님이 퇴장했습니다.", clientSock);      // 잠금 블록 밖에서 호출한다. (broadcast가 자체적으로 잠그기 때문)
    }
    closesocket(clientSock);
}

int main() {
    // 소켓 기능 활성화
    WSADATA wsaData;            // winsock 정보를 받을 변수 선언.
    // WSAStartup을 호출해서 winsock 사용을 선언하고, 사용할 버전은 2.2를 사용한다고 선언하고 wsaData는 부가 정보들을 받는다.
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        cerr << "WSAStartup 실패" << endl;    // WSAStartup이 성공하면 0을 반환. 그렇지 않으면 오류메시지 출력.
        return 1;
    }

    // 2. socket()            → 리슨 소켓 생성, INVALID_SOCKET 검사
    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);   // listenSock이라는 변수를 선언하고, socket으로 IPv4주소를 사용하는 TCP 소켓을 생성하여 저장한다.
    if (listenSock == INVALID_SOCKET) {                                      // listenSock의 변수값이 INVALID_SOCKET이면, 즉 제대로 된 소켓을 생성하여 저장하지 못했다면 오류가 난 것을 취급.
        cerr << "socket 실패, 오류 번호: " << WSAGetLastError() << endl;     // 해당 오류가 어떤 오류인지 출력.
        WSACleanup();
        return 1;
    }
    cout << "[서버] 소켓 생성 성공" << endl;


    // 3. sockaddr_in 채우기  → family, port(htons), addr(INADDR_ANY)
    sockaddr_in serverAddr = {};                      // 해당 주소와 포트를 담을 sockaddr_in의 변수를 선언과 동시에 0으로 초기화한다.
    serverAddr.sin_family = AF_INET;                  // 주소종류를 IPv4로 설정.
    serverAddr.sin_port = htons(PORT);                // 포트 (네트워크 바이트 순서로 변환), 메모리에 어느 바이트를 먼저 저장하느냐가 컴퓨터 마다 다르기 때문에 통일해주기 위해서 사용.
    serverAddr.sin_addr.s_addr = htonl(INADDR_ANY);   // 이 PC의 모든 IP주소에서 접속 허용


    // 4. bind()              → SOCKET_ERROR 검사
    if (bind(listenSock, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {     // 만들어 놓은 listenSock과 주소 정보인 serverAddr를 하나로 연결하여 bind한다. bind하는 데 에러가 발생 시에 조건문이 실행된다.
                                                                                            // (sockaddr*)은 형변환으로, bind는 여러 종류의 주소를 받는 범용 함수이기때문에 매개변수 타입이 sockaddr*로 정해져 있어서 같은 타입으로 형변환을 시켜줘야 오류가 생기지 않는다.
        cerr << "bind 실패, 오류 번호: " << WSAGetLastError() << endl;
        closesocket(listenSock);                                                            // 소켓은 만들어졌으니 닫아야 함
        WSACleanup();
        return 1;
    }
    cout << "[서버] bind 성공 (포트 " << PORT << ")" << endl;

    // 5. listen()
    if (listen(listenSock, SOMAXCONN) == SOCKET_ERROR) {                    // listen으로 listenSock 소켓을 최대 대기열 크기로 설정해서 접속 대기 상태로 만든다.
        cerr << "listen 실패, 오류 번호: " << WSAGetLastError() << endl;    // listen 실패 시에 아래 조건문 실행.
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }
    cout << "[서버] 접속 대기 중..." << endl;

    // 6. accept()            → 접속이 올 때마다 전용 소켓을 받고, 그 클라이언트를 담당할 스레드를 만든다.
    while (true) {                               // 서버가 꺼질 때까지 접속을 계속 받기 위한 반복. (한 번만 받으면 두 번째 클라이언트를 못 받는다.)
        sockaddr_in clientAddr = {};             // 접속한 클라이언트의 주소를 저장하기 위해서 초기화해둠. 반복마다 새로 만들어 이전 접속자 정보가 남지 않게 한다.
        int clientLen = sizeof(clientAddr);      // 위에서 만든 변수의 크기를 저장해두는 변수 선언. accept가 이 크기만큼만 주소를 채운다.

        // accept를 이용해서 대기열이 비어있으면 대기, 접속이 이루어지면 접속자의 IP와 포트는 clientAddr에, 실제 크기는 clientLen에, 그 클라이언트 전용 소켓은 clientSock에 저장된다.
        SOCKET clientSock = accept(listenSock, (sockaddr*)&clientAddr, &clientLen);

        if (clientSock == INVALID_SOCKET) {      // accept가 실패했으면 아래 조건문 실행.
            cerr << "accept 실패, 오류 번호: " << WSAGetLastError() << endl;
            break;                               // 접속을 더 받을 수 없으므로 반복을 빠져나가 종료 정리로 간다.
        }

        char ip[INET_ADDRSTRLEN];                                   // IP를 문자열로 담을 공간 선언.
        inet_ntop(AF_INET, &clientAddr.sin_addr, ip, sizeof(ip));   // clientAddr에 있는 IPv4 주소를 문자열로 바꿔 ip에 담는다.
        cout << "[서버] 클라이언트 접속됨: " << ip << ":" << ntohs(clientAddr.sin_port) << endl;


        thread t(handleClient, clientSock);      // handleClient(clientSock)를 새 스레드에서 실행한다. main은 기다리지 않고 바로 다음 accept로 돌아간다.
        t.detach();                              // 스레드를 독립적으로 돌게 놓아준다. (join/detach 없이 t가 사라지면 프로그램이 비정상 종료됨)
    }

    // 7. 종료 정리            → accept가 실패해서 반복을 빠져나왔을 때만 도달한다.
    closesocket(listenSock);        // listenSock을 닫는다. (clientSock은 각 스레드의 handleClient가 닫는다.)
    WSACleanup();                   // WSAStartup을 했으므로, 닫아준다.
    return 0;
}