"""A refused openACE command must not open the stock WARNING / RESTART popup."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / 'client-preload/unified-ui/native'

LIVE = ('openace: Head 2 could not be unloaded: the filament did not leave the '
        'toolhead. Clear the path, then try again. Try again.')
STRIPPED = LIVE[len('openace: '):]


def build_and_run(tmp_path, name, source):
    path = tmp_path / (name + '.cpp')
    path.write_text(source)
    exe = tmp_path / name
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-I' + str(NATIVE.parent), '-I' + str(NATIVE),
                    '-I' + str(ROOT / 'client-preload/openace-compat/screen1113/source/client'),
                    '-I' + str(ROOT / 'client-preload/openace-compat/screen1113/source/vendor'),
                    str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def test_message_owned_and_shown(tmp_path):
    build_and_run(tmp_path, 'message', r'''
#include "openace_command_error.hpp"
#include <cassert>
using namespace wmp_ui::native;
using wmp_ui::Json;
int main() {
 const std::string live="LIVE",stripped="STRIPPED";
 assert(openace_command_error_text(("!! "+live).c_str())==stripped);
 assert(openace_command_error_text(live.c_str())==stripped);
 assert(openace_command_error_text(("!! Error evaluating 'gcode_macro OPENACE_UNLOAD:gcode': gcode.CommandError: "+live).c_str())==stripped);
 assert(openace_command_error_text(("Error evaluating 'gcode_macro X:gcode': "+live).c_str())==stripped);
 assert(openace_command_error_text("!! openace:Head 2 is busy.  ")=="Head 2 is busy.");
 assert(openace_command_error_text("!! Move out of range: 0.000 400.000 0.000 [0.000]").empty());
 assert(openace_command_error_text("!! ZRU-B001: Screen-Mainboard communication error").empty());
 assert(openace_command_error_text("// openace: a note").empty());
 assert(openace_command_error_text("!! openace:   ").empty());
 assert(openace_command_error_text(nullptr).empty());
 {std::string long_text="!! openace: "+std::string(600,'x');assert(openace_command_error_text(long_text.c_str()).empty());}
 const Json ready{{"fresh",true},{"printer_state","ready"},{"owner","openace"}};
 assert(openace_command_error_owned(ready));
 for(const auto*state:{"shutdown","error","startup"}){auto d=ready;d["printer_state"]=state;assert(!openace_command_error_owned(d));}
 {auto d=ready;d["fresh"]=false;assert(!openace_command_error_owned(d));}
 for(const auto&bad:{Json(),Json::array(),Json{{"fresh","bad"},{"printer_state","ready"}},Json{{"fresh",true}}})assert(!openace_command_error_owned(bad));
 auto repairs=ready;repairs["filament_repairs"]={{{"head","h1"},{"label","Head 2 needs attention"},{"reason",stripped}}};
 assert(openace_command_error_shown(repairs,stripped,true));
 assert(!openace_command_error_shown(repairs,stripped,false)); // Filament page not visible.
 assert(!openace_command_error_shown(repairs,"Head 2 is busy.",true));
 {auto d=repairs;d["fresh"]=false;assert(!openace_command_error_shown(d,stripped,true));}
 {auto d=repairs;d["filament_repairs"]=17;assert(!openace_command_error_shown(d,stripped,true));}
}
'''.replace('"LIVE"', '"' + LIVE + '"').replace('"STRIPPED"', '"' + STRIPPED + '"'))


def test_warning_callback_keeps_stock_popup_except_ready_openace_refusal(tmp_path):
    build_and_run(tmp_path, 'callback', r'''
#define WMP_NATIVE_TEST 1
#include "native/bootstrap.cpp"
#include <cassert>
using wmp_ui::Json;
static unsigned warnings=0;
static void warning(char*){++warnings;}
struct Port : wmp_openace::NativeUi {
 bool profile1113()const override{return true;}bool frame(wmp_openace::Frame&,void*)override{return false;}
 void*create(void*,Kind,Event,void*,std::uint64_t)override{assert(false);return nullptr;}
 void erase(void*)override{assert(false);}void rect(void*,wmp_openace::Rect)override{}
 void literal_text(void*,const std::string&)override{}void hidden(void*,bool)override{}void behind_stock(void*)override{}
 std::uint64_t enqueue(const std::string&)override{assert(false);return 0;}
 std::int64_t now_ms()const override{return 1000;}
};
struct Http : wmp_openace::HttpPort {
 std::string get(const std::string&)override{assert(false);return {};}
 std::string post(const std::string&,const std::string&)override{assert(false);return {};}
};
namespace wmp_ui {namespace native {
void*test_stock_colour_picker(void*,int){assert(false);return nullptr;}
StockTextKeyboardState&test_text_keyboard_state(){static StockTextKeyboardState state;return state;}
void*test_resolve(std::uintptr_t){assert(false);return nullptr;}
struct RuntimeReceiptTest {
 static void status(Runtime&r,const std::string&state){
  r.status_.received(1000);r.status_.edit()={{"fresh",state=="ready"},{"printer_state",state},{"owner","openace"}};
 }
 static void stale(Runtime&r){r.status_.received(-1);}
 static std::string refusal(Runtime&r){std::string out;out.swap(r.openace_refusal_);return out;}
};
}}
int main(){
 using namespace wmp_openace;
 using wmp_ui::native::RuntimeReceiptTest;
 char live[]="!! LIVE";
 char wrapped[]="!! Error evaluating 'gcode_macro OPENACE_UNLOAD:gcode': gcode.CommandError: LIVE";
 char range[]="!! Move out of range: 0.000 400.000 0.000 [0.000]";
 original_warning_callback.store(&warning);
 unified_warning_callback(live);assert(warnings==1); // runtime absent -> stock
 Http http;Port port;wmp_openace::UiChannel channel;ScreenRuntime r(http,port,channel);
 runtime.store(&r);
 RuntimeReceiptTest::status(r,"ready");
 unified_warning_callback(live);assert(warnings==1&&RuntimeReceiptTest::refusal(r)=="STRIPPED");
 unified_warning_callback(wrapped);assert(warnings==1&&RuntimeReceiptTest::refusal(r)=="STRIPPED");
 unified_warning_callback(range);assert(warnings==2&&RuntimeReceiptTest::refusal(r).empty()); // other errors unchanged
 for(const auto*state:{"shutdown","error"}){
  RuntimeReceiptTest::status(r,state);const auto before=warnings;
  unified_warning_callback(live);assert(warnings==before+1&&RuntimeReceiptTest::refusal(r).empty()); // RESTART kept
 }
 RuntimeReceiptTest::status(r,"ready");RuntimeReceiptTest::stale(r);
 {const auto before=warnings;unified_warning_callback(live);assert(warnings==before+1&&RuntimeReceiptTest::refusal(r).empty());}
 runtime.store(nullptr);
}
'''.replace('LIVE', LIVE).replace('"STRIPPED"', '"' + STRIPPED + '"'))
