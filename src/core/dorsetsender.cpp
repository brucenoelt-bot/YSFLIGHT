#include <winsock2.h>
#pragma comment(lib,"ws2_32.lib")
namespace {
struct DorsetSender {
    SOCKET sock=INVALID_SOCKET;
    sockaddr_in dest={};
    bool started=false;
    DorsetSender(){
        WSADATA info;
        if(WSAStartup(MAKEWORD(2,2),&info)!=0) return;
        started=true;
        sock=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        if(sock==INVALID_SOCKET) return;
        u_long nonblocking=1;
        if(ioctlsocket(sock,FIONBIO,&nonblocking)!=0){
            closesocket(sock);
            sock=INVALID_SOCKET;
        }
        dest.sin_family=AF_INET;
        dest.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        dest.sin_port=htons(49517);
    }
    ~DorsetSender(){
        if(sock!=INVALID_SOCKET) closesocket(sock);
        if(started) WSACleanup();
    }
};
}
void DorsetSendPose(const double *frame){
    static DorsetSender sender;
    if(sender.sock!=INVALID_SOCKET)
        sendto(sender.sock,reinterpret_cast<const char *>(frame),11*sizeof(double),0,
               reinterpret_cast<const sockaddr *>(&sender.dest),sizeof(sender.dest));
}
