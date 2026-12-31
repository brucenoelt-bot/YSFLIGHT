#include <winsock2.h>
#include <chrono>
#include <cmath>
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
        sockaddr_in local=dest;
        local.sin_port=0;
        if(bind(sock,reinterpret_cast<sockaddr *>(&local),sizeof(local))!=0){
            closesocket(sock);
            sock=INVALID_SOCKET;
        }
    }
    ~DorsetSender(){
        if(sock!=INVALID_SOCKET) closesocket(sock);
        if(started) WSACleanup();
    }
    double command[8]={};
    double accepted=-1.;
    static double now(){
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool poll(double *out){
        if(sock==INVALID_SOCKET) return false;
        for(int i=0;i<64;++i){
            double v[8];
            sockaddr_in peer={};
            int len=sizeof(peer);
            int n=recvfrom(sock,reinterpret_cast<char *>(v),sizeof(v),0,reinterpret_cast<sockaddr *>(&peer),&len);
            if(n<0) break;
            if(n!=sizeof(v) || peer.sin_addr.s_addr!=dest.sin_addr.s_addr || peer.sin_port!=dest.sin_port) continue;
            bool valid=true;
            for(double x:v) if(!std::isfinite(x)) valid=false;
            if(!valid || v[0]!=608. || v[1]<command[1] || v[1]>now() || now()-v[1]>.25) continue;
            if(v[2]<0 || v[2]>1 || std::abs(v[3])>1 || std::abs(v[4])>1 || std::abs(v[5])>1 ||
               v[6]<0 || v[6]>1 || v[7]<0 || v[7]>1) continue;
            for(int k=0;k<8;++k) command[k]=v[k];
        }
        if(command[0]!=608. || now()-command[1]>.25) return false;
        for(int i=0;i<6;++i) out[i]=command[i+2];
        accepted=now();
        return true;
    }
};
DorsetSender &channel(){
    static DorsetSender sender;
    return sender;
}
}
bool DorsetInput(double *out){return channel().poll(out);}
void DorsetSendPose(double *frame){
    auto &sender=channel();
    frame[15]=DorsetSender::now();
    frame[16]=(frame[15]-sender.accepted<.25 ? 1. : 0.);
    if(sender.sock!=INVALID_SOCKET)
        sendto(sender.sock,reinterpret_cast<const char *>(frame),17*sizeof(double),0,
               reinterpret_cast<const sockaddr *>(&sender.dest),sizeof(sender.dest));
}
