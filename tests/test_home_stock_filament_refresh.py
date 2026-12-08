"""Execute the frozen Home refresh with its filament-only tail replaced."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import pytest

ROOT=Path(__file__).resolve().parents[1]
CLIENT=ROOT/'analysis/fw_1.1.13_payload/root/home/t13dp/TM_T1/bin/client'


@pytest.fixture(scope='module')
def stock():
    if not CLIENT.is_file():pytest.skip('retained stock client required')
    capstone=pytest.importorskip('capstone');pytest.importorskip('unicorn')
    data=CLIENT.read_bytes();profile=json.loads((ROOT/'client-preload/unified-ui/native/profile1113.json').read_text())
    assert hashlib.sha256(data).hexdigest()==profile['client_sha256']
    symbols={p[2]:int(p[0],16) for row in subprocess.check_output(['nm','-n',str(CLIENT)],text=True).splitlines() if len(p:=row.split())==3}
    rows={r['name']:int(r['address'],16) for r in profile['functions']}
    headers=struct.unpack_from('<Q',data,32)[0];size,count=struct.unpack_from('<HH',data,54)
    loads=[s for i in range(count) if (s:=struct.unpack_from('<IIQQQQQQ',data,headers+i*size))[0]==1]
    start=rows['main_update_common'];end=rows['main_common_return']+12
    decoder=capstone.Cs(capstone.CS_ARCH_ARM64,0);decoder.detail=True
    instructions=list(decoder.disasm(data[start-0x400000:end-0x400000],start))
    calls={i.address:i.operands[0].imm for i in instructions if i.mnemonic=='bl'}
    assert rows['main_filament_updates']==0x51df74 and rows['main_common_return']==0x51e168
    assert next(i for i in instructions if i.address==rows['main_common_return']).mnemonic=='ldr'
    return data,loads,symbols,rows,calls


def execute(stock,patched,selected,loaded,counter):
    import unicorn
    from unicorn import arm64_const as r
    data,loads,symbols,rows,calls=stock
    emu=unicorn.Uc(unicorn.UC_ARCH_ARM64,unicorn.UC_MODE_ARM)
    emu.mem_map(0x400000,((max(s[3]+s[6] for s in loads)+4095)&~4095)-0x400000)
    for _,_,offset,address,_,length,_,_ in loads:emu.mem_write(address,data[offset:offset+length])
    emu.mem_map(0x20000000,0x200000)
    def integer(name,value):emu.mem_write(symbols[name],struct.pack('<i',value))
    integer('current_thr_number',4);integer('current_extruder',selected);integer('device_type',2)
    integer('_ZZL20update_common_statusvE3cnt',counter)
    emu.mem_write(symbols['filament_detected'],bytes([loaded]*4))
    for i in range(4):emu.mem_write(symbols['_ZL12img_filament']+8*i,struct.pack('<Q',0x100+i))
    emu.mem_write(symbols['_ZL7img_led'],struct.pack('<Q',0x200));emu.mem_write(symbols['_ZL7img_fan'],struct.pack('<Q',0x201))
    emu.mem_write(symbols['fan_speed'],bytes([1,0,0]));emu.mem_write(symbols['led_on'],b'\x01')
    if patched:emu.mem_write(rows['main_filament_updates'],struct.pack('<IIQ',0x58000050,0xd61f0200,rows['main_common_return']))
    events=[]
    def hook(uc,address,size,_):
        if address not in calls:return
        target=calls[address];x0=uc.reg_read(r.UC_ARM64_REG_X0);x1=uc.reg_read(r.UC_ARM64_REG_X1)
        events.append((address,target,x0,x1))
        result=1 if target==symbols['_Z18get_GPIO2_B4_valuev'] else 0x20101000 if target in (0x445860,rows['lv_i18n_get_text']) else 0
        uc.reg_write(r.UC_ARM64_REG_X0,result);uc.reg_write(r.UC_ARM64_REG_X30,address+4);uc.reg_write(r.UC_ARM64_REG_PC,address+4)
    emu.hook_add(unicorn.UC_HOOK_CODE,hook)
    sp=0x200ff000;stop=0x201ff000;sentinels={getattr(r,'UC_ARM64_REG_X'+str(i)):0x100000+i for i in range(19,30)}
    for register,value in sentinels.items():emu.reg_write(register,value)
    emu.reg_write(r.UC_ARM64_REG_SP,sp);emu.reg_write(r.UC_ARM64_REG_X30,stop)
    emu.emu_start(rows['main_update_common'],stop,timeout=5000000,count=1000000)
    assert emu.reg_read(r.UC_ARM64_REG_PC)==stop and emu.reg_read(r.UC_ARM64_REG_SP)==sp
    assert all(emu.reg_read(register)==value for register,value in sentinels.items())
    count=struct.unpack('<i',emu.mem_read(symbols['_ZZL20update_common_statusvE3cnt'],4))[0]
    return events,count,bytes(emu.mem_read(symbols['led_on'],1))


@pytest.mark.parametrize('selected',[0,2,99])
@pytest.mark.parametrize('loaded',[0,1])
@pytest.mark.parametrize('counter',[0,49])
def test_home_replacement_keeps_temperature_light_fan_and_frame(stock,selected,loaded,counter):
    before,count,led=execute(stock,False,selected,loaded,counter)
    after,new_count,new_led=execute(stock,True,selected,loaded,counter)
    rows=stock[3];site=rows['main_filament_updates'];image=rows['lv_img_set_src']
    assert after==[call for call in before if call[0]<site]
    assert len([call for call in before if call[1]==image and call[2] in range(0x100,0x104)])==4
    assert not any(call[1]==image and call[2] in range(0x100,0x104) for call in after)
    assert {call[2] for call in after if call[1]==image}=={0x200,0x201}
    assert (count,led)==(new_count,new_led)


def test_home_tips_skip_only_when_stock_widgets_match(tmp_path):
    native = ROOT / 'client-preload/unified-ui/native'
    header = (native / 'stock_home_labels.hpp').read_text()
    # refresh_home_tips writes custom captions through home_status_label.
    start = header.index('inline void home_status_label(')
    end = header.index('inline void refresh_home_icons()', start)
    # The ARM-only guard opens between the two; the host build takes both.
    excerpt = header[start:end].replace('#if defined(__aarch64__)\n', '', 1)
    source = tmp_path / 'tips.cpp'
    source.write_text(r'''
#define WMP_NATIVE_TEST
#include "stock_api.hpp"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <string>
#include <sys/mman.h>
namespace wmp_ui { namespace native {
''' + excerpt + r'''
static bool busy=false, hidden=true;
static unsigned calls=0;
static bool printing(){return busy;}
static bool flag(void*,unsigned){return hidden;}
static const char* caption(void* p){return static_cast<const char*>(p);}
static const char* translated(const char* p){return p;}
static void update(){++calls;}
static bool invalid(void*){return false;}
void* test_resolve(std::uintptr_t entry){
 if(entry==lv_obj_is_valid)return reinterpret_cast<void*>(&invalid);
 if(entry==main_update_tips)return reinterpret_cast<void*>(&update);
 if(entry==stock_is_printing)return reinterpret_cast<void*>(&printing);
 if(entry==lv_obj_has_flag)return reinterpret_cast<void*>(&flag);
 if(entry==lv_label_get_text)return reinterpret_cast<void*>(&caption);
 assert(entry==lv_i18n_get_text);return reinterpret_cast<void*>(&translated);
}
}}
int main(){
 using namespace wmp_ui::native;
 for(auto page:{0x386c000UL,0x386d000UL,0xe645000UL})
  assert(mmap(reinterpret_cast<void*>(page),4096,PROT_READ|PROT_WRITE,
              MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=MAP_FAILED);
 auto& state=*new(reinterpret_cast<void*>(0xe645338))std::string("standby");
 auto& tip=*reinterpret_cast<const char**>(0x386ced0);
 auto& button=*reinterpret_cast<const char**>(0x386d030);
 *reinterpret_cast<void**>(0x386d010)=&state;
 bool covered=false;
 auto refresh=[&]{refresh_home_tips([&](void*){return covered;},[]{stock_function<void(*)()>(main_update_tips)();});};
 tip=" ";refresh();assert(calls==0);
 busy=true;hidden=false;state="printing";tip="Printing...";button="PAUSE";
 refresh();assert(calls==0);
 state="paused";refresh();assert(calls==1);
 tip="Printing is paused.";button="RESUME";refresh();assert(calls==1);
 hidden=true;covered=true;refresh();assert(calls==1);
 covered=false;refresh();assert(calls==2);hidden=false;
 auto* transition=reinterpret_cast<unsigned char*>(0xe645378);
 for(int i=0;i<4;++i){transition[i]=1;refresh();transition[i]=0;}
 assert(calls==6);state="error";refresh();assert(calls==7);
}
''')
    executable = tmp_path / 'tips'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Werror', '-I'+str(native),
                    str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)


def test_print_caption_boxes_track_bar_geometry(tmp_path):
    native = ROOT / 'client-preload/unified-ui/native'
    header = (native / 'stock_home_labels.hpp').read_text()
    fn = header[header.index('inline void position_print_captions()'):header.index('inline void refresh_home_icons()')]
    source = tmp_path / 'boxes.cpp'
    source.write_text(r'''
#define WMP_NATIVE_TEST
#include "stock_api.hpp"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <sys/mman.h>
namespace wmp_ui { namespace native {
''' + fn + r'''
struct Box {short left,top,right,bottom;};
int layouts=0,styles=0;
void coords(void*o,void*out){std::memcpy(out,o,sizeof(Box));}
void width(void*o,int w){auto*b=static_cast<Box*>(o);b->right=b->left+w-1;}
void style(void*,int align,unsigned selector){assert(align==3 && selector==0);++styles;}
void align(void*o,void*a,int side,int x,int y){
 auto*b=static_cast<Box*>(o);auto*r=static_cast<Box*>(a);
 assert((side==12||side==15)&&x==0&&y==0);++layouts;
 int w=b->right-b->left+1,h=b->bottom-b->top+1;
 b->right=r->right;b->left=b->right-w+1;b->top=side==12?r->top-h:r->bottom+1;b->bottom=b->top+h-1;
}
void* test_resolve(std::uintptr_t a){
 if(a==lv_obj_get_coords)return reinterpret_cast<void*>(&coords);
 if(a==lv_obj_set_width)return reinterpret_cast<void*>(&width);
 if(a==lv_obj_set_style_text_align)return reinterpret_cast<void*>(&style);
 assert(a==lv_obj_align_to);return reinterpret_cast<void*>(&align);
}
}}
int main(){
 using namespace wmp_ui::native;
 for(auto a:{0x386c000UL,0x386d000UL})assert(mmap(reinterpret_cast<void*>(a),4096,
 PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=MAP_FAILED);
 Box bar{118,418,356,429},time{316,398,356,417},layer{333,430,356,449};
 *reinterpret_cast<void**>(0x386d050)=&bar;*reinterpret_cast<void**>(0x386d068)=&time;
 *reinterpret_cast<void**>(0x386d070)=&layer;
 position_print_captions();assert(layouts==0);
 *reinterpret_cast<unsigned char*>(0x386ceb8)=1;
 position_print_captions();assert(layouts==2&&styles==2&&time.left==238&&layer.left==238);
 for(int tick=0;tick<200;++tick)position_print_captions();
 assert(layouts==2&&styles==2);
 bar.right+=20;position_print_captions();assert(layouts==4&&styles==4&&layer.right==376);
 ++bar.top;++bar.bottom;position_print_captions();assert(layouts==6&&styles==4&&time.bottom==418);
}
''')
    binary = tmp_path / 'boxes'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Werror', '-I'+str(native),
                    str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def test_print_caption_updates_follow_visible_changes(tmp_path):
    native = ROOT / 'client-preload/unified-ui/native'
    source = tmp_path / 'captions.cpp'
    source.write_text(r'''
#define WMP_NATIVE_TEST
#include "stock_print_captions.hpp"
#include <cassert>
#include <sys/mman.h>
using namespace wmp_ui::native;
struct Label {std::string text; int writes=0;};
static int layer=1,percent=-1,bar_writes=0,full_calls=0;
static void set(void*p,const char*s){auto&l=*static_cast<Label*>(p);++l.writes;l.text=s;}
static const char* get(void*p){return static_cast<Label*>(p)->text.c_str();}
static std::string time_text(int s){return std::to_string(s/60)+"m";}
static void bar(void*,int value,int animate){assert(animate);percent=value;++bar_writes;}
static int current(void*){return percent;}
static bool printing(){return true;}
static void full(){++full_calls;}
static int cur_layer(){return layer;}
static int total_layers(){return 100;}
static int estimate(int elapsed,int,float fraction){return int(elapsed/fraction);}
void* wmp_ui::native::test_resolve(std::uintptr_t a){
#define RESOLVE(id,fn) if(a==id)return reinterpret_cast<void*>(&fn)
 RESOLVE(stock_is_printing,printing);RESOLVE(main_update_printing,full);
 RESOLVE(lv_label_get_text,get);RESOLVE(lv_label_set_text,set);
 RESOLVE(lv_bar_get_value,current);RESOLVE(lv_bar_set_value,bar);
 RESOLVE(0x616b78,time_text);RESOLVE(0x51ef98,estimate);
 RESOLVE(0x51f088,cur_layer);RESOLVE(0x51f004,total_layers);
 assert(false);return nullptr;
}
int main(){
 for(auto a:{0x384e000UL,0x386c000UL,0x386d000UL,0xe644000UL,0xe645000UL})
  assert(mmap(reinterpret_cast<void*>(a),4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=MAP_FAILED);
 auto& recovery=*new(reinterpret_cast<void*>(0xe644fd0))std::string("False");
 auto& pos=*reinterpret_cast<int*>(0xe64587c);pos=10;
 *reinterpret_cast<int*>(0xe645534)=100;*reinterpret_cast<int*>(0xe64552c)=600;
 *reinterpret_cast<float*>(0xe645854)=1.f;
 auto& duration=*reinterpret_cast<float*>(0xe645454);duration=59.f;
 Label labels[5];for(int i=0;i<5;++i)reinterpret_cast<void**>(0x386d050)[i]=&labels[i];
 for(int i=0;i<200;++i)refresh_print_captions();
 assert(bar_writes==1&&percent==10&&labels[1].text=="10%"&&labels[2].text=="0m");
 for(int i=1;i<5;++i)assert(labels[i].writes==1);
 assert(labels[3].text=="9m left");
 duration=60;refresh_print_captions();assert(labels[2].text=="1m"&&labels[2].writes==2);
 layer=10;refresh_print_captions();assert(labels[4].text=="10/100"&&labels[4].writes==2);
 // Time left is the estimate times the file still to read.
 pos=50;refresh_print_captions();assert(labels[3].text=="5m left"&&bar_writes==2);
 recovery="True";*reinterpret_cast<int*>(0xe645058)=60;refresh_print_captions();
 assert(labels[2].text=="2m"&&labels[3].text=="5m left");
 *reinterpret_cast<unsigned char*>(0x384e060)=1;refresh_print_captions();assert(full_calls==1&&labels[3].text=="5m left");
 *reinterpret_cast<unsigned char*>(0x384e060)=0;recovery="False";
 pos=10;*reinterpret_cast<int*>(0xe64552c)=0;
 refresh_print_captions();assert(labels[2].text=="1m"&&labels[3].text=="— left");
 *reinterpret_cast<int*>(0xe64552c)=600;
 pos=95;refresh_print_captions();assert(labels[3].text=="<1m left");
 pos=100;refresh_print_captions();assert(labels[3].text=="0m left");
 // Live dev-preview-5, WMP_DP5_TOWER_T0: a 6m37s estimate after about 3 min
 // of START_PRINT preparation. Elapsed includes the preparation; time left
 // does not.
 *reinterpret_cast<int*>(0xe64552c)=397;duration=180;
 pos=0;refresh_print_captions();assert(labels[2].text=="3m"&&labels[3].text=="6m left");
 duration=240;pos=8;refresh_print_captions();assert(labels[2].text=="4m"&&labels[3].text=="6m left");
 // Without file progress, estimate minus elapsed.
 *reinterpret_cast<int*>(0xe645534)=0;refresh_print_captions();assert(labels[3].text=="2m left");
 *reinterpret_cast<int*>(0xe645534)=100;
 // Days and hours from 100 h left, at low progress too.
 duration=60;pos=10;*reinterpret_cast<int*>(0xe64552c)=672000; // 0.9 * 672000 s = 168 h
 refresh_print_captions();assert(labels[3].text=="7d 0h left");
 pos=0;*reinterpret_cast<int*>(0xe64552c)=100*3600-60;
 refresh_print_captions();assert(labels[3].text=="5999m left");
 *reinterpret_cast<int*>(0xe64552c)=100*3600;
 refresh_print_captions();assert(labels[3].text=="4d 4h left");
 *reinterpret_cast<int*>(0xe64552c)=2400*3600;
 refresh_print_captions();assert(labels[3].text=="100d left");
 assert(long_remaining_text(100*3600-1).empty());
}
''')
    binary = tmp_path / 'captions'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Werror', '-I'+str(native),
                    str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def test_long_remaining_caption_fits_the_stock_box(tmp_path):
    """Remaining-time captions fit one line of the half-bar box in the stock font."""
    if not CLIENT.is_file():
        pytest.skip('retained stock client required')
    pytest.importorskip('unicorn')
    import sys
    sys.path.insert(0, str(ROOT/'tests'))
    from native_font_measure import StockFontMeasure
    data = CLIENT.read_bytes()
    # Stock Home: lv_obj_set_size(bar, 239, 12); remaining label font
    # MyriadPro_Regular_16 (ADRP/ADD 0x26297a0) before its text colour.
    for address, word in [(0x51d8b0, 0x52801de1), (0x51d8ac, 0x52800182),
                          (0x51daec, 0x90010860), (0x51daf0, 0x911e8001)]:
        assert int.from_bytes(data[address-0x400000:address-0x400000+4], 'little') == word, hex(address)
    box = 239 // 2
    native = ROOT / 'client-preload/unified-ui/native'
    source = tmp_path / 'long.cpp'
    source.write_text(r'''
#define WMP_NATIVE_TEST
#include "stock_print_captions.hpp"
#include <cstdio>
#include <limits>
void* wmp_ui::native::test_resolve(std::uintptr_t){return nullptr;}
int main(){
 for(int s:{100*3600,168*3600+59*60,99*24*3600+23*3600,2400*3600,std::numeric_limits<int>::max()})
  std::printf("%s\n",wmp_ui::native::long_remaining_text(s).c_str());
}
''')
    binary = tmp_path / 'long'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Werror', '-I'+str(native),
                    str(source), '-o', str(binary)], check=True)
    texts = subprocess.run([str(binary)], check=True, capture_output=True, text=True).stdout.split('\n')[:-1]
    assert texts == ['4d 4h', '7d 0h', '99d 23h', '100d', '24855d']
    measure = StockFontMeasure(ROOT)
    font = 0x26297a0
    line = measure.measure(font, 'Ag', 4000)[1]
    # The stock hours format still fits below 100 h.
    for text in [t + ' left' for t in texts] + ['99h59m left']:
        width, height = measure.measure(font, text, box)
        assert width <= box and height == line, (text, width, height)


def test_home_icons_only_write_changed_sources(tmp_path):
    native = ROOT / 'client-preload/unified-ui/native'
    header = (native / 'stock_home_labels.hpp').read_text()
    fn = header[header.index('inline void refresh_home_icons()'):header.index('inline void refresh_home_status()')]
    source = tmp_path / 'icons.cpp'
    source.write_text(r'''
#define WMP_NATIVE_TEST
#include "stock_api.hpp"
#include <cassert>
#include <cstring>
#include <string>
#include <sys/mman.h>
namespace wmp_ui { namespace native {
''' + fn + r'''
struct Icon {std::string value;int writes=0;};
static int gpio=-1,reads=0;
static int read_light(){++reads;return gpio;}
static const void* src(void*p){return static_cast<Icon*>(p)->value.c_str();}
static int type(const void*p){return *static_cast<const char*>(p)=='/'?1:0;}
static void set(void*p,const void*s){auto& icon=*static_cast<Icon*>(p);++icon.writes;icon.value=static_cast<const char*>(s);}
void* test_resolve(std::uintptr_t a){
 if(a==0x62529c)return reinterpret_cast<void*>(&read_light);
 if(a==lv_img_get_src)return reinterpret_cast<void*>(&src);
 if(a==lv_img_src_get_type)return reinterpret_cast<void*>(&type);
 assert(a==lv_img_set_src);return reinterpret_cast<void*>(&set);
}
}}
int main(){
 using namespace wmp_ui::native;
 for(auto a:{0x879000UL,0x384e000UL,0x386c000UL,0x386f000UL})
  assert(mmap(reinterpret_cast<void*>(a),4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=MAP_FAILED);
 for(auto a:{0x879680UL,0x8795b8UL,0x8796b0UL,0x8795f0UL})
  std::strcpy(reinterpret_cast<char*>(a),("/"+std::to_string(a)).c_str());
 Icon light,fan;*reinterpret_cast<void**>(0x386cf98)=&light;*reinterpret_cast<void**>(0x386cfa0)=&fan;
 auto* speeds=reinterpret_cast<unsigned char*>(0x386f4e0);
 for(int i=0;i<100;++i)refresh_home_icons();
 assert(reads==2&&light.writes==1&&fan.writes==1);
 auto& tick=*reinterpret_cast<int*>(0x384e064);
 for(int value:{1,-1,0}){gpio=value;tick=49;refresh_home_icons();}
 assert(reads==5&&light.writes==3&&light.value==reinterpret_cast<const char*>(0x8795b8));
 for(int i=0;i<3;++i){speeds[i]=1;refresh_home_icons();speeds[i]=0;refresh_home_icons();}
 assert(fan.writes==7&&fan.value==reinterpret_cast<const char*>(0x8795f0));
 fan.value.clear();refresh_home_icons();assert(fan.writes==8);
}
''')
    binary = tmp_path / 'icons'
    subprocess.run(['g++', '-std=c++11', '-Wall', '-Werror', '-I'+str(native),
                    str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
