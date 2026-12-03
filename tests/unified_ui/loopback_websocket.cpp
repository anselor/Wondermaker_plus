// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/loopback_websocket.hpp"
#include <cassert>
#include <iostream>
using namespace wmp_ui;using namespace wmp_ui::native;
int main(int argc,char**argv){
 assert(argc==4);
 assert(LoopbackWebSocket::accept_key("dGhlIHNhbXBsZSBub25jZQ==")=="s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
 LoopbackWebSocket socket(std::uint16_t(std::stoi(argv[1])),unsigned(std::stoi(argv[3])));
 try{
  socket.connect();
  socket.subscribe({{"wmp_screen",nullptr},{"extruder",Json::array({"temperature","target","can_extrude"})}});
  std::vector<std::string> received;
  const auto until=LoopbackWebSocket::now_ms()+2000;
  while(LoopbackWebSocket::now_ms()<until){
   auto messages=socket.receive();received.insert(received.end(),messages.begin(),messages.end());
   if(received.size()>=2){
    assert(std::string(argv[2])=="messages");
    assert(Json::parse(received[0]).at("initial")==1);
    assert(Json::parse(received[1]).at("delta")==2);
    return 0;
   }
  }
 }catch(const std::exception&){assert(std::string(argv[2])=="error");assert(!socket.connected());return 0;}
 return 2;
}
