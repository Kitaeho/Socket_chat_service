#include <WinSock2.h>		// windows 소켓 전용 함수 선언.
#include <WS2tcpip.h>		// 숫자 IP를 문자열로 변환, 도메인 이름을 IP로 바꿔 주는 등의 보조기능을 위해 선언
#include <iostream>
#include <string>
#include <thread>
#pragma comment(lib, "ws2_32.lib")      // ws2_32.lib을 열어서 실제 구현과 연결해줌.

using namespace std;

const int PORT = 9000;              // 서버와 클라이언트가 사용할 사전에 약속한 포트번호

// 서버가 보내는 메시지를 계속 받아서 출력하는 함수. 별도 스레드에서 실행한다.
// 입력(getline)을 기다리는 중에도 다른 사람의 메시지를 받으려면 받는 일을 따로 맡겨야 해서 분리했다.
void receiveLoop(SOCKET sock) {
    char buf[1024];                                         // 받은 데이터를 담을 공간
    string pending;                                         // 아직 \n을 못 만난 데이터를 모아 두는 버퍼
    while (true) {
        int n = recv(sock, buf, sizeof(buf), 0);            // 서버가 보낼 때까지 기다렸다가 buf에 받는다.
        if (n > 0) {
            pending.append(buf, n);                         // 받은 n바이트를 버퍼 뒤에 이어 붙인다.

            size_t pos;
            while ((pos = pending.find('\n')) != string::npos) {   // \n이 있는 동안 한 줄씩 꺼낸다.
                string msg = pending.substr(0, pos);
                pending.erase(0, pos + 1);

                cout << "\r" << string(40, ' ') << "\r";    // 입력 안내 줄을 지운다. (\r은 커서를 줄 맨 앞으로 옮긴다.)
                cout << msg << endl;                        // 서버가 보낸 메시지는 이미 [닉네임] 형태이므로 그대로 출력한다.
                cout << "[나] " << flush;                   // 지운 입력 안내를 다시 출력한다.
            }
        }
        else if (n == 0) {                                  // 서버가 연결을 닫음
            cout << "\r" << string(40, ' ') << "\r";
            cout << "[클라이언트] 서버가 연결을 닫음" << endl;
            break;
        }
        else {                                              // 오류. 내가 quit 해서 소켓을 닫았을 때도 여기로 온다.
            cout << "\r" << string(40, ' ') << "\r";
            cerr << "recv 실패, 오류 번호: " << WSAGetLastError() << endl;
            break;
        }
    }
}

int main() {
    // 소켓 기능 활성화
    WSADATA wsaData;            // winsock 정보를 받을 변수 선언.
    // WSAStartup을 호출해서 winsock 사용을 선언하고, 사용할 버전은 2.2를 사용한다고 선언하고 wsaData는 부가 정보들을 받는다.
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        cerr << "WSAStartup 실패" << endl;    // WSAStartup이 성공하면 0을 반환. 그렇지 않으면 오류메시지 출력.
        return 1;
    }

    // 2. socket()            → 서버와 통신할 TCP 소켓 Sock 생성, INVALID_SOCKET 검사
    SOCKET Sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);   // Sock이라는 변수를 선언하고, socket으로 IPv4주소를 사용하는 TCP 소켓을 생성하여 저장한다.
    if (Sock == INVALID_SOCKET) {                                      // Sock의 변수값이 INVALID_SOCKET이면, 즉 제대로 된 소켓을 생성하여 저장하지 못했다면 오류가 난 것을 취급.
        cerr << "socket 실패, 오류 번호: " << WSAGetLastError() << endl;     // 해당 오류가 어떤 오류인지 출력.
        WSACleanup();
        return 1;
    }
    cout << "[클라이언트] 소켓 생성 성공" << endl;


    // 3. sockaddr_in 채우기  → family, port(htons), addr(inet_pton)
    sockaddr_in serverAddr = {};                      // 해당 주소와 포트를 담을 sockaddr_in의 변수를 선언과 동시에 0으로 초기화한다.
    serverAddr.sin_family = AF_INET;                  // 주소종류를 IPv4로 설정.
    serverAddr.sin_port = htons(PORT);                // 포트 (네트워크 바이트 순서로 변환), 메모리에 어느 바이트를 먼저 저장하느냐가 컴퓨터 마다 다르기 때문에 통일해주기 위해서 사용.
    inet_pton(AF_INET, "127.0.0.1", &serverAddr.sin_addr);  // 문자열 IP "127.0.0.1"을 숫자로 변환해서 sin_addr에 넣는다.


    // 4. connect()
    if (connect(Sock, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {            // 위에서 채운 주소 serverAddr로 소켓 Sock을 이용하여 연결 요청을 보낸다.
        cerr << "connect 실패, 오류 번호: " << WSAGetLastError() << endl;
        closesocket(Sock);
        WSACleanup();
        return 1;
    }

    // 5. 접속 성공 여부
    cout << "[클라이언트] 서버 접속 성공" << endl;

    // 닉네임을 입력받아 서버에 가장 먼저 보낸다. (서버는 첫 데이터를 닉네임으로 취급한다.)
    string nick;
    while (nick.empty()) {                                       // 빈 닉네임은 허용하지 않는다.
        cout << endl;
        cout << "닉네임 입력 : ";
        getline(cin, nick);
    }
    string nickData = nick + "\n";
    if (send(Sock, nickData.c_str(), (int)nickData.size(), 0) == SOCKET_ERROR) {
        cerr << "전송 실패, 오류 번호: " << WSAGetLastError() << endl;
        closesocket(Sock);
        WSACleanup();
        return 1;
    }

    cout << endl;
    cout << "나가기 => 'quit'" << endl;
    cout << "현재 접속자 확인 => '/list'" << endl;
    cout << "귓속말 => '/w [사용자] [메시지]'" << endl << endl;

    thread recvThread(receiveLoop, Sock);                // 받는 일은 이 스레드가 맡는다.
    recvThread.detach();                                 // 독립적으로 돌게 놓아준다. (join/detach 없이 사라지면 프로그램이 비정상 종료됨)

    // send를 이용해서 입력받은 메시지를 서버로 전송하기
    string line;
    while (true) {
        cout << "[나] ";                                                             // 입력 안내 겸, 내가 보낸 메시지 표시
        getline(cin, line);                                                          // 메시지를 입력받아서 line에 저장.
        if (line == "quit") break;                                                   // quit 입력 시 연결 종료.
        string data = line + "\n";
        int sent = send(Sock, data.c_str(), (int)data.size(), 0);                    // Sock에 입력받은 line을 line의 바이트만큼 전송한다.  sent에는 실제로 전송된 바이트 수가 저장된다.
        if (sent == SOCKET_ERROR) {
            cerr << "전송 실패, 오류 번호: " << WSAGetLastError() << endl;
            break;
        }
    }


    // 6. 종료
    closesocket(Sock);
    WSACleanup();
    return 0;
}