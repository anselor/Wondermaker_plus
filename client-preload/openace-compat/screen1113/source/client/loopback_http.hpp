#pragma once
#include "loopback_transport.hpp"
namespace wmp_openace {
// screen1113 path policy over the shared loopback transport: the openACE
// status queries and raw G-code script posts only.
class LoopbackHttp : public HttpPort, private LoopbackTransport {
public:
 explicit LoopbackHttp(std::uint16_t port=7125,unsigned timeout_ms=500):LoopbackTransport(port,timeout_ms,timeout_ms){
  if(!port||!timeout_ms||timeout_ms>2000)throw std::runtime_error("invalid local HTTP bound");
 }
 std::string get(const std::string&path)override {
  if(path!=ScreenWorker::query()&&path!=ScreenWorker::management_query())throw std::runtime_error("unsupported UI query");
  return request("GET",path,"");
 }
 std::string post(const std::string&path,const std::string&body)override {
  if(path!="/printer/gcode/script"||body.size()>512)throw std::runtime_error("unsupported UI command");
  return request("POST",path,body);
 }
};
}
