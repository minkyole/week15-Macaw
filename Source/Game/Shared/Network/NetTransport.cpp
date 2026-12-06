#include <WinSock2.h>
#include <WS2tcpip.h>

#include "NetTransport.h"
#include "Core/Log/Log.h"

#include <array>
#include <format>

namespace Game {

    namespace {
        DEFINE_LOG_CATEGORY_STATIC(LogNetTransport, Log, All);
        constexpr std::size_t HeaderSize{3};
        // 메시지 길이는 헤더 2바이트에 담기므로 65535바이트가 최대입니다. 게임 상태(NPC 수십 명)는 8KB를 넘을 수 있습니다.
        constexpr std::size_t MaxPayloadSize{65535};
        // 클라이언트가 로딩 등으로 잠깐 멈춰도 끊기지 않도록 송수신 버퍼를 넉넉히 둡니다.
        constexpr std::size_t MaxBufferSize{1024 * 1024};

        bool SetNonBlocking(SOCKET Socket) {
            u_long Enabled{1};
            return ioctlsocket(Socket, FIONBIO, &Enabled) == 0;
        }

        SOCKET OpenSocket(const Core::FString& Host, std::uint16_t Port, bool Listen, Core::FString& Error) {
            addrinfo Hints{};
            Hints.ai_family = AF_INET;
            Hints.ai_socktype = SOCK_STREAM;
            Hints.ai_protocol = IPPROTO_TCP;
            Hints.ai_flags = Listen ? AI_NUMERICHOST : 0;
            addrinfo* Addresses{};
            const int ResolveError{getaddrinfo(Host.c_str(), std::to_string(Port).c_str(), &Hints, &Addresses)};
            if (ResolveError != 0) {
                Error = std::format("Cannot resolve {}:{} ({}).", Host, Port, ResolveError);
                return INVALID_SOCKET;
            }

            SOCKET Result{INVALID_SOCKET};
            int SocketError{};
            for (const addrinfo* Address{Addresses}; Address != nullptr; Address = Address->ai_next) {
                const SOCKET Socket{socket(Address->ai_family, Address->ai_socktype, Address->ai_protocol)};
                if (Socket == INVALID_SOCKET) {
                    SocketError = WSAGetLastError();
                    continue;
                }
                if (SetNonBlocking(Socket)) {
                    if (Listen) {
                        const int Exclusive{1};
                        if (setsockopt(Socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&Exclusive), sizeof(Exclusive)) == 0 && bind(Socket, Address->ai_addr, static_cast<int>(Address->ai_addrlen)) == 0 && listen(Socket, SOMAXCONN) == 0) {
                            Result = Socket;
                            break;
                        }
                    } else {
                        if (connect(Socket, Address->ai_addr, static_cast<int>(Address->ai_addrlen)) == 0) {
                            Result = Socket;
                            break;
                        }
                        if (WSAGetLastError() == WSAEWOULDBLOCK) {
                            fd_set Writable{};
                            fd_set Failed{};
                            FD_SET(Socket, &Writable);
                            FD_SET(Socket, &Failed);
                            timeval Timeout{5, 0};
                            const int Selected{select(0, nullptr, &Writable, &Failed, &Timeout)};
                            if (Selected > 0) {
                                int ErrorSize{sizeof(SocketError)};
                                if (getsockopt(Socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&SocketError), &ErrorSize) == 0 && SocketError == 0 && FD_ISSET(Socket, &Writable)) {
                                    Result = Socket;
                                    break;
                                }
                            } else {
                                SocketError = Selected == 0 ? WSAETIMEDOUT : WSAGetLastError();
                            }
                            closesocket(Socket);
                            continue;
                        }
                    }
                }
                SocketError = WSAGetLastError();
                closesocket(Socket);
            }

            freeaddrinfo(Addresses);
            if (Result == INVALID_SOCKET) {
                Error = std::format("Cannot {} {}:{} ({}).", Listen ? "listen on" : "connect to", Host, Port, SocketError);
            }
            return Result;
        }
    }

    FNetConnection::FNetConnection(Uint64 Socket)
        : mSocket{Socket} {
        const int NoDelay{1};
        setsockopt(static_cast<SOCKET>(mSocket), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&NoDelay), sizeof(NoDelay));
    }

    FNetConnection::~FNetConnection() {
        closesocket(static_cast<SOCKET>(mSocket));
    }

    bool FNetConnection::Poll() {
        if (!Flush()) {
            return false;
        }
        const SOCKET Socket{static_cast<SOCKET>(mSocket)};
        std::array<char, 4096> Buffer{};
        const int Received{recv(Socket, Buffer.data(), static_cast<int>(Buffer.size()), 0)};
        if (Received == SOCKET_ERROR) {
            return WSAGetLastError() == WSAEWOULDBLOCK;
        }
        if (Received == 0 || mReceive.size() + static_cast<std::size_t>(Received) > MaxBufferSize) {
            return false;
        }

        mReceive.append(Buffer.data(), static_cast<std::size_t>(Received));
        return true;
    }

    bool FNetConnection::Flush() {
        if (mSend.empty()) {
            return true;
        }

        const SOCKET Socket{static_cast<SOCKET>(mSocket)};
        const int Sent{send(Socket, mSend.data(), static_cast<int>(mSend.size()), 0)};
        if (Sent > 0) {
            mSend.erase(0, static_cast<std::size_t>(Sent));
            return true;
        }
        return Sent == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
    }

    bool FNetConnection::Queue(Game::ENetMessage Type, std::string_view Payload) {
        if (Payload.size() > MaxPayloadSize || mSend.size() + HeaderSize + Payload.size() > MaxBufferSize) {
            // 어느 한도를 넘었는지 남깁니다(메시지 하나가 너무 큼 / 상대가 못 받아 쌓인 송신 데이터가 넘침).
            MACAW_LOG(LogNetTransport, Warning, "Cannot queue net message {}: payload {} bytes (limit {}), pending send {} bytes (buffer limit {}). {}",
                static_cast<int>(Type), Payload.size(), MaxPayloadSize, mSend.size(), MaxBufferSize,
                Payload.size() > MaxPayloadSize ? "Payload too large." : "Send buffer full.");
            return false;
        }

        mSend.push_back(static_cast<char>(Payload.size() >> 8));
        mSend.push_back(static_cast<char>(Payload.size() & 0xff));
        mSend.push_back(static_cast<char>(Type));
        mSend.append(Payload);
        return true;
    }

    bool FNetConnection::Read(Game::FNetMessage& Message) {
        if (mReceive.size() < HeaderSize) {
            return false;
        }

        const std::size_t PayloadSize{(static_cast<std::size_t>(static_cast<unsigned char>(mReceive[0])) << 8) | static_cast<unsigned char>(mReceive[1])};
        if (PayloadSize > MaxPayloadSize) {
            Message = {};
            mReceive.clear();
            return true;
        }
        if (mReceive.size() < HeaderSize + PayloadSize) {
            return false;
        }

        Message.mType = static_cast<Game::ENetMessage>(static_cast<unsigned char>(mReceive[2]));
        Message.mPayload.assign(mReceive.data() + HeaderSize, PayloadSize);
        mReceive.erase(0, HeaderSize + PayloadSize);
        return true;
    }

    bool FNetConnection::HasPendingSend() const {
        return !mSend.empty();
    }

    FNetDriver::FNetDriver() = default;

    FNetDriver::~FNetDriver() {
        if (mListener != INVALID_SOCKET) {
            closesocket(static_cast<SOCKET>(mListener));
        }
        if (mInitialized) {
            WSACleanup();
        }
    }

    bool FNetDriver::Listen(const Core::FString& Host, std::uint16_t Port, Core::FString& Error) {
        if (!Initialize(Error) || mListener != INVALID_SOCKET) {
            return false;
        }

        mListener = OpenSocket(Host, Port, true, Error);
        return mListener != INVALID_SOCKET;
    }

    std::uint16_t FNetDriver::GetListenPort() const {
        sockaddr_in Address{};
        int Length{sizeof(Address)};
        if (mListener == INVALID_SOCKET || getsockname(static_cast<SOCKET>(mListener), reinterpret_cast<sockaddr*>(&Address), &Length) != 0) {
            return 0;
        }
        return ntohs(Address.sin_port);
    }

    std::unique_ptr<Game::FNetConnection> FNetDriver::Accept() {
        const SOCKET Socket{accept(static_cast<SOCKET>(mListener), nullptr, nullptr)};
        if (Socket == INVALID_SOCKET) {
            return {};
        }
        if (!SetNonBlocking(Socket)) {
            closesocket(Socket);
            return {};
        }

        return std::unique_ptr<Game::FNetConnection>{new Game::FNetConnection{Socket}};
    }

    std::unique_ptr<Game::FNetConnection> FNetDriver::Connect(const Core::FString& Host, std::uint16_t Port, Core::FString& Error) {
        if (!Initialize(Error)) {
            return {};
        }

        const SOCKET Socket{OpenSocket(Host, Port, false, Error)};
        return Socket != INVALID_SOCKET ? std::unique_ptr<Game::FNetConnection>{new Game::FNetConnection{Socket}} : nullptr;
    }

    bool FNetDriver::Initialize(Core::FString& Error) {
        if (!mInitialized) {
            WSADATA Data{};
            const int Result{WSAStartup(MAKEWORD(2, 2), &Data)};
            if (Result != 0) {
                Error = std::format("Cannot initialize WinSock ({}).", Result);
                return false;
            }
            mInitialized = true;
        }

        return true;
    }

}
