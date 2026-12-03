#include "native/helper_worker.hpp"
#include <cassert>
#include <vector>
using namespace wmp_ui;using namespace wmp_ui::native;
using Worker=HelperWorker<std::string,std::vector<std::string>>;
struct Gate{
 std::mutex mutex;std::condition_variable wake;unsigned entered=0,released=0;
 void enter(){std::unique_lock<std::mutex>lock(mutex);const auto ticket=++entered;wake.notify_all();wake.wait(lock,[&]{return released>=ticket;});}
 void wait(unsigned n){std::unique_lock<std::mutex>lock(mutex);assert(wake.wait_for(lock,std::chrono::seconds(3),[&]{return entered>=n;}));}
 void release(){std::lock_guard<std::mutex>lock(mutex);++released;wake.notify_all();}
};
template<class P>void until(const Worker&w,P p){
 for(int i=0;i<300;++i){{std::lock_guard<std::mutex>lock(w.mutex());if(p())return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}
 assert(false);
}
int main(){
 Gate gate;Worker*self=nullptr;
 Worker worker("helper worker test",[&](Worker::Lock&held,std::string&job){
  assert(held.owns_lock()&&self->busy()&&!self->pending());
  held.unlock();gate.enter();
  if(job=="throw")throw std::runtime_error("job failed");
  held.lock();self->result().push_back(job);
 });
 self=&worker;
 {std::lock_guard<std::mutex>lock(worker.mutex());
  assert(!worker.active()&&worker.queued().empty()&&worker.result().empty());
  assert(!worker.fresh()&&worker.stale_reason()=="Status is not fresh.");
  worker.observe(Json{{"session_id","a"}},true);
  assert(worker.fresh()&&worker.stale_reason().empty()&&worker.helper().value("session_id","")=="a");
  worker.observe(Json{{"session_id","b"}},true,true);
  assert(worker.helper().value("session_id","")=="a"); // unchanged keeps the snapshot
  assert(!worker.reject("expected rejection"));
  worker.post("first");assert(worker.pending()&&worker.queued()=="first");}
 gate.wait(1);
 {std::lock_guard<std::mutex>lock(worker.mutex()); // the job runs without the lock
  assert(worker.busy()&&!worker.pending()&&worker.queued().empty());
  worker.post("throw");assert(worker.active());}
 gate.release();gate.wait(2);
 {std::lock_guard<std::mutex>lock(worker.mutex());assert(worker.result()==std::vector<std::string>{"first"});
  worker.post("dropped");worker.drop();assert(worker.pending()==false&&worker.busy());}
 gate.release();
 until(worker,[&]{return !worker.active();}); // a throwing job still clears busy
 {std::lock_guard<std::mutex>lock(worker.mutex());assert(worker.result().size()==1);worker.post("second");}
 gate.wait(3);gate.release();
 until(worker,[&]{return !worker.active();});
 {std::lock_guard<std::mutex>lock(worker.mutex());assert((worker.result()==std::vector<std::string>{"first","second"}));
  worker.observe(Json::object(),false);assert(!worker.fresh());}
 {Gate idle;Worker quiet("helper worker test",[&](Worker::Lock&,std::string&){idle.enter();});
  std::lock_guard<std::mutex>lock(quiet.mutex());assert(!quiet.stopping());}
 return 0;
}
