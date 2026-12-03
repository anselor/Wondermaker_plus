// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Worker-only, bounded RFC 6455 transport for the local Moonraker subscription.
// No extension/compression negotiation, remote address or command dispatch.
// Protocol reference: https://www.rfc-editor.org/rfc/rfc6455
#include "../model.hpp"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <time.h>
#include <cerrno>
#include <cstdint>
#include <stdexcept>
#include <vector>
#include <map>
#include <algorithm>
#include <cctype>
namespace wmp_ui { namespace native {
class LoopbackWebSocket {
 int fd_=-1;
 std::uint16_t port_;
 unsigned deadline_ms_;
 std::string input_,fragment_;
 bool fragmented_=false;
 std::int64_t partial_at_=-1;
 static void fail(const char*message){throw std::runtime_error(message);
 }
 static std::uint32_t rotate(std::uint32_t n,unsigned shift){return (n<<shift)|(n>>(32-shift));
 }
 static std::string sha1(std::string value){
  const std::uint64_t bits=std::uint64_t(value.size())*8;
  value.push_back(char(0x80));
  while(value.size()%64!=56)value.push_back(0);
  for(int i=7;i>=0;--i)value.push_back(char(bits>>(i*8)));
  std::uint32_t h[5]={0x67452301,0xefcdab89,0x98badcfe,0x10325476,0xc3d2e1f0};
  for(std::size_t at=0;at<value.size();at+=64){
   std::uint32_t w[80];
   for(unsigned i=0;i<16;++i){w[i]=0;
   for(unsigned j=0;j<4;++j)w[i]=(w[i]<<8)|static_cast<unsigned char>(value[at+4*i+j]);
   }
   for(unsigned i=16;i<80;++i)w[i]=rotate(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
   std::uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4];
   for(unsigned i=0;i<80;++i){std::uint32_t f,k;
    if(i<20){f=(b&c)|((~b)&d);
    k=0x5a827999;
    }else if(i<40){f=b^c^d;
    k=0x6ed9eba1;
    }else if(i<60){f=(b&c)|(b&d)|(c&d);
    k=0x8f1bbcdc;
    }else{f=b^c^d;
    k=0xca62c1d6;
    }
    const auto t=rotate(a,5)+f+e+k+w[i];
    e=d;
    d=c;
    c=rotate(b,30);
    b=a;
    a=t;
   }
   h[0]+=a;
   h[1]+=b;
   h[2]+=c;
   h[3]+=d;
   h[4]+=e;
  }
  std::string digest;
  for(auto word:h)for(int i=3;i>=0;--i)digest.push_back(char(word>>(i*8)));
  return digest;
 }
 static std::string base64(const std::string& value){
  const char*alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for(std::size_t i=0;i<value.size();i+=3){std::uint32_t n=0;
  for(unsigned j=0;j<3;++j)n=(n<<8)|(i+j<value.size()?static_cast<unsigned char>(value[i+j]):0);
   out+=alphabet[(n>>18)&63];
   out+=alphabet[(n>>12)&63];
   out+=i+1<value.size()?alphabet[(n>>6)&63]:'=';
   out+=i+2<value.size()?alphabet[n&63]:'=';
  }return out;
 }
 static std::string random_bytes(std::size_t count){
  int source=::open("/dev/urandom",O_RDONLY|O_CLOEXEC);
  if(source<0)fail("WebSocket random source unavailable");
  std::string out(count,0);
  std::size_t at=0;
  while(at<count){auto n=::read(source,&out[at],count-at);
  if(n<0&&errno==EINTR)continue;
  if(n<=0){::close(source);
  fail("WebSocket random source failed");
  }at+=std::size_t(n);
  }
  ::close(source);
  return out;
 }
 static std::string lower(std::string text){for(auto&c:text)c=char(std::tolower(static_cast<unsigned char>(c)));
 return text;
 }
 static std::string trim(std::string text){while(!text.empty()&&(text.front()==' '||text.front()=='\t'))text.erase(text.begin());
 while(!text.empty()&&(text.back()==' '||text.back()=='\t'))text.pop_back();
 return text;
 }
 bool wait(short events,std::int64_t until){
  for(;;){const auto left=until-now_ms();
  if(left<=0)return false;
  pollfd p{fd_,events,0};
  auto count=::poll(&p,1,int(left));
   if(count<0&&errno==EINTR)continue;
   if(count==0)return false;
   if(count<0||p.revents&POLLNVAL)fail("WebSocket socket unavailable");
   if(p.revents&(events|POLLERR|POLLHUP))return true;
  }
 }
 void write(const std::string& bytes,std::int64_t until){
  std::size_t at=0;
  while(at<bytes.size()){
   if(!wait(POLLOUT,until))fail("WebSocket send deadline");
   auto n=::send(fd_,bytes.data()+at,bytes.size()-at,MSG_NOSIGNAL);
   if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))continue;
   if(n<=0)fail("WebSocket send failed");
   at+=std::size_t(n);
  }
 }
 void frame(unsigned opcode,const std::string&payload){
  if(payload.size()>16384)fail("WebSocket outgoing frame too large");
  std::string bytes(1,char(0x80|opcode));
  if(payload.size()<126)bytes+=char(0x80|payload.size());
  else{bytes+=char(0xfe);
  bytes+=char(payload.size()>>8);
  bytes+=char(payload.size());
  }
  auto mask=random_bytes(4);
  bytes+=mask;
  for(std::size_t i=0;i<payload.size();++i)bytes+=char(payload[i]^mask[i%4]);
  write(bytes,now_ms()+deadline_ms_);
 }
 bool parse(std::vector<std::string>& messages){
  if(input_.size()<2)return false;
  const unsigned a=static_cast<unsigned char>(input_[0]),b=static_cast<unsigned char>(input_[1]);
  const bool fin=(a&0x80)!=0;
  const auto opcode=a&15;
  if((a&0x70)||(b&0x80))fail("Unsupported WebSocket frame flags");
  std::uint64_t size=b&127;
  std::size_t at=2;
  if(size==126){if(input_.size()<4)return false;
  size=(static_cast<unsigned char>(input_[2])<<8)|static_cast<unsigned char>(input_[3]);
  at=4;
  if(size<126)fail("Noncanonical WebSocket length");
  }
  else if(size==127){if(input_.size()<10)return false;
  size=0;
  for(unsigned i=2;i<10;++i)size=(size<<8)|static_cast<unsigned char>(input_[i]);
  at=10;
  if(size<65536)fail("Noncanonical WebSocket length");
  }
  if(size>262144||(opcode<8&&size+fragment_.size()>262144))fail("WebSocket message too large");
  if(opcode>=8&&(!fin||size>125))fail("Invalid WebSocket control frame");
  if(input_.size()<at+size)return false;
  const auto payload=input_.substr(at,std::size_t(size));
  input_.erase(0,at+std::size_t(size));
  if(opcode==8){if(size==1)fail("Invalid WebSocket close frame");
  fail("WebSocket closed");
  }
  if(opcode==9){frame(10,payload);
  return true;
  }if(opcode==10)return true;
  if(opcode==1){if(fragmented_)fail("Interleaved WebSocket message");
  if(fin)messages.push_back(payload);
  else{fragment_=payload;
  fragmented_=true;
  }}
  else if(opcode==0){if(!fragmented_)fail("Unexpected WebSocket continuation");
  fragment_+=payload;
  if(fin){messages.push_back(fragment_);
  fragment_.clear();
  fragmented_=false;
  }}
  else fail("Unsupported WebSocket opcode");
  return true;
 }
public:
 explicit LoopbackWebSocket(std::uint16_t port=7125,unsigned deadline_ms=1500):port_(port),deadline_ms_(deadline_ms){if(!port||!deadline_ms||deadline_ms>2000)fail("Invalid WebSocket transport bounds");
 }
 LoopbackWebSocket(const LoopbackWebSocket&)=delete;
 LoopbackWebSocket&operator=(const LoopbackWebSocket&)=delete;
 ~LoopbackWebSocket(){disconnect();
 }
 static std::int64_t now_ms(){timespec t{};
 if(clock_gettime(CLOCK_MONOTONIC,&t))fail("WebSocket clock unavailable");
 return std::int64_t(t.tv_sec)*1000+t.tv_nsec/1000000;
 }
 static std::string accept_key(const std::string&key){return base64(sha1(key+"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
 }
 bool connected()const{return fd_>=0;
 }
 void disconnect(){if(fd_>=0)::close(fd_);
 fd_=-1;
 input_.clear();
 fragment_.clear();
 fragmented_=false;
 partial_at_=-1;
 }
 void connect(){
  disconnect();
  try{
   const auto until=now_ms()+deadline_ms_;
   fd_=::socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
   if(fd_<0)fail("WebSocket socket unavailable");
   sockaddr_in address{};
   address.sin_family=AF_INET;
   address.sin_port=htons(port_);
   address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
   if(::connect(fd_,reinterpret_cast<sockaddr*>(&address),sizeof(address))){
    if(errno!=EINPROGRESS||!wait(POLLOUT,until))fail("WebSocket connection failed");
    int error=0;
    socklen_t length=sizeof(error);
    if(::getsockopt(fd_,SOL_SOCKET,SO_ERROR,&error,&length)||error)fail("WebSocket connection failed");
   }
   const auto key=base64(random_bytes(16));
   write("GET /websocket HTTP/1.1\r\nHost: 127.0.0.1:"+std::to_string(port_)+"\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: "+key+"\r\nSec-WebSocket-Version: 13\r\n\r\n",until);
   std::size_t end=std::string::npos;
   while((end=input_.find("\r\n\r\n"))==std::string::npos){
    if(input_.size()>8192||!wait(POLLIN,until))fail("WebSocket handshake deadline/size");
    char buffer[8192];
    auto n=::recv(fd_,buffer,sizeof(buffer),0);
    if(n<0&&(errno==EAGAIN||errno==EINTR))continue;
    if(n<=0)fail("WebSocket handshake incomplete");
    input_.append(buffer,std::size_t(n));
   }
   if(end>8192||input_.compare(0,12,"HTTP/1.1 101")||input_.size()<14||input_[12]!=' ')fail("WebSocket upgrade refused");
   std::map<std::string,std::string>headers;
   auto at=input_.find("\r\n")+2;
   while(at<end){auto next=input_.find("\r\n",at),colon=input_.find(':',at);
   if(colon==std::string::npos||colon>=next)fail("Malformed WebSocket header");
    auto name=lower(input_.substr(at,colon-at));
    if(headers.count(name))fail("Duplicate WebSocket header");
    headers[name]=trim(input_.substr(colon+1,next-colon-1));
    at=next+2;
   }
   if(lower(headers["upgrade"])!="websocket"||headers["sec-websocket-accept"]!=accept_key(key)||headers.count("sec-websocket-extensions")||headers.count("sec-websocket-protocol"))fail("Invalid WebSocket upgrade");
   const auto connection=","+lower(headers["connection"])+",";
   bool upgrade=false;
   std::size_t begin=0;
   while(begin<connection.size()){auto next=connection.find(',',begin);
   if(trim(connection.substr(begin,next-begin))=="upgrade")upgrade=true;
   if(next==std::string::npos)break;
   begin=next+1;
   }
   if(!upgrade)fail("WebSocket connection upgrade missing");
   input_.erase(0,end+4);
  }catch(...){disconnect();
  throw;
  }
 }
 void subscribe(const Json&objects){
  if(!connected()||!objects.is_object()||objects.empty()||objects.size()>32)fail("Invalid status subscription");
  frame(1,Json{{"jsonrpc","2.0"},{"id",1},{"method","printer.objects.subscribe"},{"params",{{"objects",objects}}}}.dump());
 }
 std::vector<std::string> receive(unsigned wait_ms=20){
  if(!connected()||wait_ms>50)fail("Invalid WebSocket receive");
  std::vector<std::string> messages;
  try{
   unsigned count=0;
   while(count++<64&&parse(messages)){}
   if(messages.empty()&&wait_ms&&input_.empty())wait(POLLIN,now_ms()+wait_ms);
   for(unsigned reads=0;reads<32;++reads){char buffer[8192];
   auto n=::recv(fd_,buffer,sizeof(buffer),MSG_DONTWAIT);
    if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;
    if(n<0&&errno==EINTR)continue;
    if(n<=0)fail("WebSocket read failed");
    input_.append(buffer,std::size_t(n));
    if(input_.size()>524288)fail("WebSocket receive buffer exceeded");
    count=0;
    while(count++<64&&parse(messages)){}
   }
   if(!input_.empty()||fragmented_){if(partial_at_<0)partial_at_=now_ms();
   if(now_ms()-partial_at_>deadline_ms_)fail("WebSocket fragmented message deadline");
   }else partial_at_=-1;
   return messages;
  }catch(...){disconnect();
  throw;
  }
 }
};
}}
