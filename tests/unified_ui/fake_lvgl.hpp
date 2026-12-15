// SPDX-License-Identifier: GPL-3.0-or-later
// Fake stock LVGL for host programs built with WMP_NATIVE_TEST: a Node tree
// with geometry, text, colours, flags and callbacks, and test_resolve(),
// which maps the stock 1.1.13 LVGL addresses to it. Shared by the native
// lifecycle test and the browser preview (screen_preview.cpp); each is a
// single translation unit that includes this header once.
#pragma once
#ifndef WMP_NATIVE_TEST
#error "fake_lvgl.hpp requires WMP_NATIVE_TEST"
#endif
#include "native/stock_text_keyboard.hpp"
#include "native/stock_text_keyboard_host.hpp"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
namespace fake {
using namespace wmp_ui::native;
void*async_data=nullptr;void(*async_callback)(void*)=nullptr;
int async_success(void(*callback)(void*),void*data){async_data=data;async_callback=callback;return 1;}
int async_failure(void(*)(void*),void*){return 0;}
struct Event;
struct Callback {void(*fn)(void*);int code;void*data;};
struct Node {std::string text,image,options;const void*source=nullptr; // last lv_img_set_src argument
 bool clip_corner=false;int radius=0;unsigned layout_updates=0;bool height_fixed=false;bool pending_layout=false,open=false,is_image=false,is_label=false;unsigned selected=0,state=0,zoom_factor=256,disable_writes=0;int text_alignment=0,label_long_mode=-1;std::uintptr_t font_address=0;std::uint32_t text_color=0,background_color=0;int opacity=255,background_opacity=255,border_width=0;std::vector<std::uintptr_t>styles;std::uint32_t tint[2]={0,0};unsigned tint_opa[2]={0,0};Node*parent=nullptr;std::vector<Node*>children;std::vector<Callback>callbacks;bool live=true;unsigned flags=0;int x=0,y=0,w=800,h=480,scroll=0,dir=0,inset_x=0,inset_y=0;unsigned line_point_count=0;std::uint32_t line_color=0;
 // Read only by the preview renderer: widget kind, explicit width, per-state
 // background colours and line points.
 std::string kind;bool width_fixed=false;std::map<unsigned,std::uint32_t>backgrounds;std::vector<std::pair<int,int>>points;};
unsigned home_events=0;
unsigned char menu_selection=255;
unsigned style_resets=0;
void clear_styles(void*p){++style_resets;static_cast<Node*>(p)->styles.clear();}
void menu(void*,unsigned char selected){menu_selection=selected;}
void page_route(const char*){}
std::string video_translation="Video";
const char*translate(const char*text){return std::string(text)=="Video"?video_translation.c_str():text;}
void line_points(void*p,const void*points,std::uint16_t n){auto*node=static_cast<Node*>(p);node->line_point_count=n;
 const auto*xy=static_cast<const std::int16_t*>(points);node->points.clear();if(xy)for(unsigned i=0;i<n;++i)node->points.emplace_back(xy[2*i],xy[2*i+1]);}
struct Event {Node*node;int code;void*data;};
std::vector<std::unique_ptr<Node>>nodes;std::function<void(Node*)>layout_hook;
Node* make(void*p){nodes.emplace_back(new Node);auto*n=nodes.back().get();n->parent=static_cast<Node*>(p);if(p)n->parent->children.push_back(n);return n;}
void*make_label(void*p){auto*n=make(p);n->is_label=true;n->kind="label";return n;}
void*make_button(void*p){auto*n=make(p);n->kind="button";return n;}
void*make_image(void*p){auto*n=make(p);n->kind="image";return n;}
void*make_line(void*p){auto*n=make(p);n->kind="line";return n;}
void*make_dropdown(void*p){auto*n=make(p);n->kind="dropdown";return n;}
Node*screen=make(nullptr),*top=make(nullptr),*sys=make(nullptr);Node*scrolling=nullptr;
bool check_type(void*p,const void*type){if(type==reinterpret_cast<const void*>(lv_label_class))return static_cast<Node*>(p)->is_label;if(type==reinterpret_cast<const void*>(0x3636328))return !static_cast<Node*>(p)->is_image;assert(type==reinterpret_cast<const void*>(lv_img_class));return static_cast<Node*>(p)->is_image;}
void label_mode(void*p,int mode){static_cast<Node*>(p)->label_long_mode=mode;}
void set_width(void*p,int w){static_cast<Node*>(p)->w=w;static_cast<Node*>(p)->width_fixed=true;}
int outer_width(void*p){auto*n=static_cast<Node*>(p);return n->pending_layout?0:n->w;}int outer_height(void*p){auto*n=static_cast<Node*>(p);return n->pending_layout?0:n->h;}
void*display(){return reinterpret_cast<void*>(1);}void*active(void*){return screen;}void*top_layer(void*){return top;}void*sys_layer(void*){return sys;}
bool live(void*p){return p&&static_cast<Node*>(p)->live;}
void flag(void*p,unsigned f){static_cast<Node*>(p)->flags|=f;}void unflag(void*p,unsigned f){static_cast<Node*>(p)->flags&=~f;}bool has(void*p,unsigned f){return (static_cast<Node*>(p)->flags&f)!=0;}
bool defer_sizes=false;
struct DeferredSizes {DeferredSizes(){defer_sizes=true;}~DeferredSizes(){defer_sizes=false;}};
void pos(void*p,int x,int y){auto*n=static_cast<Node*>(p);n->x=x;n->y=y;}void size(void*p,int w,int h){auto*n=static_cast<Node*>(p);n->w=w;n->h=h;n->width_fixed=true;n->height_fixed=true;if(defer_sizes)n->pending_layout=true;}
void align(void*p,int anchor,int x,int y){assert(anchor==1);pos(p,x,y);}
int width(void*p){auto*n=static_cast<Node*>(p);return n->pending_layout?0:n->w-n->inset_x;}int height(void*p){auto*n=static_cast<Node*>(p);return n->pending_layout?0:n->h-n->inset_y;}
// lv_obj_get_coords: the node's own position, or with screen_coords set its
// screen position (the sum of its ancestors' positions), as on the device.
bool screen_coords=false;
void coords(void*p,void*out){auto*n=static_cast<Node*>(p);int x=n->x,y=n->y;if(screen_coords)for(auto*a=n->parent;a;a=a->parent){x+=a->x;y+=a->y;}
 auto*a=static_cast<short*>(out);a[0]=x;a[1]=y;a[2]=x+n->w-1;a[3]=y+n->h-1;}
unsigned count(void*p){return static_cast<Node*>(p)->children.size();}void*child(void*p,int i){return static_cast<Node*>(p)->children.at(i);}void*parent(void*p){return static_cast<Node*>(p)->parent;}
// Button-caption sweep (tests/test_unified_ui.py): with WMP_CAPTION_SWEEP set,
// each distinct caption of a button-sized clickable widget is written as one
// JSON line when the button is tapped, when it is deleted and at exit.
struct CaptionSweep {
 std::FILE*out=nullptr;std::set<std::string>seen;
 CaptionSweep(){if(const char*path=std::getenv("WMP_CAPTION_SWEEP"))out=std::fopen(path,"w");}
 ~CaptionSweep(){if(!out)return;for(const auto&n:nodes)if(n->live)button(n.get());std::fclose(out);}
 static std::string quoted(const std::string&text){std::string q="\"";for(char c:text){if(c=='"'||c=='\\')q+='\\';if(c=='\n'){q+="\\n";continue;}q+=c;}return q+"\"";}
 void button(const Node*b){
  if(!out||!b||!(b->flags&2)||b->h>80||b->w>400)return;
  for(const auto*c:b->children)caption(b,c);
 }
 // One caption label of a clickable widget; also for wide rows whose
 // caption box is the label's own (setting rows).
 void caption(const Node*b,const Node*c){
  if(!out||!b||!c)return;
  if(c->live&&c->is_label&&!c->text.empty()){
   char line[256];std::snprintf(line,sizeof(line),",\"font\":%lu,\"w\":%d,\"h\":%d,\"mode\":%d,\"button_w\":%d,\"button_h\":%d}\n",
    static_cast<unsigned long>(c->font_address),c->w,c->h,c->label_long_mode,b->w,b->h);
   auto row="{\"text\":"+quoted(c->text)+line;
   if(seen.insert(row).second)std::fputs(row.c_str(),out);
  }
 }
};
CaptionSweep caption_sweep;
void send(Node*n,int code){if(code==7)caption_sweep.button(n);auto callbacks=n->callbacks;for(auto cb:callbacks)if(cb.code==code||cb.code==0){Event e{n,code,cb.data};cb.fn(&e);}}
int event_send(void*p,int code,void*){assert(static_cast<Node*>(p)->live);send(static_cast<Node*>(p),code);return 1;}
// Vendor maintenance bytes read by the nozzle scrub (nozzle_scrub_vendor.hpp).
unsigned char vendor_rapid_mode=1,vendor_selected[4]={0,0,0,0},vendor_pairing_failed=0;std::uint32_t vendor_heads=4;
void*vendor_rows[6]={}; // auto_check_rows: the Maintenance auto_check_prepare_page row buttons
unsigned char guide_selected[4]={0,0,0,0};std::uint32_t vendor_calibration_status=0;
// lv_disp_get_inactive_time: milliseconds since the last touch. 0 is a touch now.
std::uint32_t inactive_ms=3600000;std::uint32_t inactive(void*){return inactive_ms;}
void del(void*p){auto*n=static_cast<Node*>(p);assert(n->live);caption_sweep.button(n);send(n,33);auto children=n->children;for(auto*c:children)del(c);n->live=false;n->callbacks.clear();if(n->parent){auto&v=n->parent->children;v.erase(std::remove(v.begin(),v.end(),n),v.end());}}
void clean(void*p){auto children=static_cast<Node*>(p)->children;for(auto*c:children)del(c);}
bool unbind(void*p,void(*fn)(void*)){auto&v=static_cast<Node*>(p)->callbacks;for(auto it=v.begin();it!=v.end();++it)if(it->fn==fn){v.erase(it);return true;}return false;}
const char*get_text(void*p){return static_cast<Node*>(p)->text.c_str();}
void append_text(void*p,const char*s){static_cast<Node*>(p)->text+=s;}
void erase_text_char(void*p){auto&s=static_cast<Node*>(p)->text;if(s.empty())return;auto i=s.size()-1;while(i>0&&(static_cast<unsigned char>(s[i])&0xc0)==0x80)--i;s.erase(i);}
void*bind(void*,void(*)(void*),int,void*);
bool text_constructor_fails=false;
void*key_value(void*p){return const_cast<char*>(static_cast<Node*>(p)->options.c_str());}
void make_text_keys(void*parent){
 auto&s=wmp_ui::native::test_text_keyboard_state();s.count=0;
 for(const auto*key:{"a","A","space","del","enter","back","大写","小写","123","ABC","next","pre"}){
  auto*n=make(parent);n->options=key;s.keys[s.count++]=n;bind(n,reinterpret_cast<void(*)(void*)>(text_key_event),7,nullptr);
 }
}
void make_text_keyboard(void*parent){
 auto&s=wmp_ui::native::test_text_keyboard_state();assert(s.edit_type==0);
 s.wifi=1;s.modal=make(parent);s.text=make(s.modal);s.background=make(s.modal);
 if(text_constructor_fails)throw std::runtime_error("Stock constructor failed");
 make_text_keys(s.background);
}
bool fail_binding=false;
void*bind(void*p,void(*fn)(void*),int code,void*data){if(fail_binding)return nullptr;static_cast<Node*>(p)->callbacks.push_back({fn,code,data});return p;}
void*callback_data(void*p,void(*fn)(void*)){for(const auto&cb:static_cast<Node*>(p)->callbacks)if(cb.fn==fn)return cb.data;return nullptr;}
int code(void*e){return static_cast<Event*>(e)->code;}void*userdata(void*e){return static_cast<Event*>(e)->data;}void*target(void*e){return static_cast<Event*>(e)->node;}
void*indev(){return reinterpret_cast<void*>(2);}
// lv_indev_get_point: the touch point tests set (screen coordinates).
short touch_point[2]={0,0};
void indev_point(void*,void*out){auto*p=static_cast<short*>(out);p[0]=touch_point[0];p[1]=touch_point[1];}void*scroll_obj(void*){return scrolling;}
void clip_corner(void*p,bool value,unsigned){static_cast<Node*>(p)->clip_corner=value;}
void radius(void*p,int value,unsigned){static_cast<Node*>(p)->radius=value;}
void background_colour(void*p,std::uint32_t v,int selector){static_cast<Node*>(p)->background_color=v;static_cast<Node*>(p)->backgrounds[unsigned(selector)]=v;}
void text_alignment(void*p,int v,unsigned){static_cast<Node*>(p)->text_alignment=v;}
void text_colour(void*p,std::uint32_t v,int){static_cast<Node*>(p)->text_color=v;}
unsigned text_writes=0;
void border_width(void*p,int width,int){static_cast<Node*>(p)->border_width=width;}
void move_to_index(void*obj,int index){
 auto*node=static_cast<Node*>(obj);
 auto&children=node->parent->children;
 auto from=std::find(children.begin(),children.end(),node);
 assert(from!=children.end()&&index>=0&&static_cast<std::size_t>(index)<children.size());
 children.erase(from);children.insert(children.begin()+index,node);
}
void remove_style(void*,void*,unsigned){}void style(void*,int,int){}void color(void*p,std::uint32_t v,int){static_cast<Node*>(p)->line_color=v;}void one_int(void*,int){}void text(void*p,const char*value){++text_writes;static_cast<Node*>(p)->text=value;}// A label nobody sized gets the height LVGL measures on a layout update:
// lines times its font's line height. A wrapping label (LV_LABEL_LONG_WRAP,
// the default) with a set width wraps at spaces, with glyphs taken as half
// the font size wide; other long modes and unsized widths keep one line per
// newline. Fonts other than the stock Myriad Pro sizes count as Regular 16.
void label_font(std::uintptr_t font,int&px,int&line){
 struct F{std::uintptr_t a;int px,line;};
 static const F fonts[]={{MyriadPro_Bold_20,20,MyriadPro_Bold_20_line_height},{MyriadPro_Bold_24,24,MyriadPro_Bold_24_line_height},
  {MyriadPro_Bold_30,30,MyriadPro_Bold_30_line_height},{MyriadPro_Regular_16,16,MyriadPro_Regular_16_line_height},
  {MyriadPro_Regular_20,20,MyriadPro_Regular_20_line_height},{MyriadPro_Regular_22,22,MyriadPro_Regular_22_line_height},
  {MyriadPro_Regular_24,24,MyriadPro_Regular_24_line_height}};
 px=16;line=MyriadPro_Regular_16_line_height;for(const auto&f:fonts)if(f.a==font){px=f.px;line=f.line;}
}
int label_lines(const std::string&text,int columns){
 int lines=0;std::size_t start=0;
 while(true){
  const auto end=text.find('\n',start);const auto segment=text.substr(start,end==std::string::npos?std::string::npos:end-start);
  int used=0,count=1;std::size_t i=0;
  while(i<segment.size()){
   while(i<segment.size()&&segment[i]==' ')++i;
   int word=0;while(i<segment.size()&&segment[i]!=' '){if((static_cast<unsigned char>(segment[i])&0xc0)!=0x80)++word;++i;}
   if(!word)break;
   const int need=used?used+1+word:word;
   if(need<=columns){used=need;continue;}
   if(used){++count;used=0;}
   while(word>columns){++count;word-=columns;}
   used=word;
  }
  lines+=count;
  if(end==std::string::npos)break;
  start=end+1;
 }
 return lines;
}
void measure_label(Node*n){
 if(!n->is_label||n->height_fixed)return;
 int px=16,line=0;label_font(n->font_address,px,line);
 const bool wrap=n->label_long_mode<=0&&n->width_fixed;
 n->h=line*label_lines(n->text,wrap?std::max(1,n->w*2/px):1<<20);
}
void update(void*p){auto*n=static_cast<Node*>(p);++n->layout_updates;n->pending_layout=false;for(auto*c:n->children)update(c);measure_label(n);if(layout_hook)layout_hook(n);}
const void*image_source(void*p){return static_cast<Node*>(p)->image.c_str();}
int image_type(const void*p){return p&&*static_cast<const char*>(p)?1:3;}
bool decoder_fails=false;
int image_info(const void*,void*header){if(decoder_fails)return 0;*static_cast<std::uint32_t*>(header)=(400U<<10)|(200U<<21);return 1;}
void image_src(void*p,const void*path){static_cast<Node*>(p)->image=static_cast<const char*>(path);static_cast<Node*>(p)->source=path;}
void image_button_src(void*p,int state,const void*left,const void*middle,const void*right){assert(state==0||state==1);assert(!left&&!right);image_src(p,middle);}
void tint(void*p,std::uint32_t value,unsigned selector){assert(selector==0||selector==0x20);static_cast<Node*>(p)->tint[selector?1:0]=value;}
void tint_opacity(void*p,unsigned char value,unsigned selector){assert(selector==0||selector==0x20);static_cast<Node*>(p)->tint_opa[selector?1:0]=value;}
void add_style(void*p,const void*value,unsigned){static_cast<Node*>(p)->styles.push_back(reinterpret_cast<std::uintptr_t>(value));}
void font(void*p,const void*f,unsigned){static_cast<Node*>(p)->font_address=reinterpret_cast<std::uintptr_t>(f);}
void options(void*p,const char*text){static_cast<Node*>(p)->options=text;}
void selected(void*p,unsigned value){static_cast<Node*>(p)->selected=value;}
unsigned get_selected(void*p){return static_cast<Node*>(p)->selected;}
bool is_open(void*p){return static_cast<Node*>(p)->open;}
void close_dropdown(void*p){static_cast<Node*>(p)->open=false;send(static_cast<Node*>(p),32);}
Node*popup_owner=nullptr,*popup_list=nullptr;
void*list(void*p){return p==popup_owner?popup_list:p;}
bool has_state(void*p,unsigned state){return (static_cast<Node*>(p)->state&state)==state;}
void add_state(void*p,unsigned state){auto*n=static_cast<Node*>(p);if(state&128)++n->disable_writes;n->state|=state;}
void clear_state(void*p,unsigned state){static_cast<Node*>(p)->state&=~state;}
void background_opacity(void*p,int value,unsigned){static_cast<Node*>(p)->background_opacity=value;}
void opacity(void*p,int value,unsigned){static_cast<Node*>(p)->opacity=value;}
void zoom(void*p,unsigned value){static_cast<Node*>(p)->zoom_factor=value;}
void set_dir(void*p,int d){static_cast<Node*>(p)->dir=d;}int get_scroll(void*p){return static_cast<Node*>(p)->scroll;}void set_scroll(void*p,int y,int){static_cast<Node*>(p)->scroll=y;}
}
namespace wmp_ui {namespace native {
StockTextKeyboardState&test_text_keyboard_state(){static StockTextKeyboardState state;return state;}
void*test_resolve(std::uintptr_t a){
if(a==0x38626e8){static const std::string asset("stock-white-filament.bin");return const_cast<std::string*>(&asset);}
 if(a==is_rapid_mode)return &fake::vendor_rapid_mode;
 if(a==auto_check_selected)return fake::vendor_selected;
 if(a==auto_check_rows)return fake::vendor_rows;
 if(a==calibration_selected)return fake::guide_selected;
 if(a==auto_checking_status)return &fake::vendor_calibration_status;
 if(a==current_thr_number)return &fake::vendor_heads;
 if(a==knife_pairing_failed)return &fake::vendor_pairing_failed;
 #define MAP(name,fn) if(a==name)return reinterpret_cast<void*>(&fake::fn)
 MAP(lv_obj_set_width,set_width);MAP(lv_obj_check_type,check_type);MAP(lv_obj_get_width,outer_width);MAP(lv_obj_get_height,outer_height);
 MAP(lv_obj_get_event_user_data,callback_data);
 MAP(lv_obj_set_style_opa,opacity);
 MAP(lv_obj_remove_event_cb,unbind);MAP(lv_textarea_set_text,text);MAP(lv_textarea_get_text,get_text);
 MAP(lv_textarea_add_text,append_text);MAP(lv_textarea_del_char,erase_text_char);
 MAP(text_key_user_data,key_value);MAP(draw_text_keyboard,make_text_keyboard);MAP(create_text_keys,make_text_keys);
 MAP(lv_dropdown_create,make_dropdown);MAP(lv_dropdown_set_options,options);MAP(lv_dropdown_set_selected,selected);MAP(lv_dropdown_get_selected,get_selected);MAP(lv_dropdown_is_open,is_open);MAP(lv_dropdown_close,close_dropdown);MAP(lv_dropdown_get_list,list);MAP(lv_obj_add_style,add_style);MAP(lv_obj_set_style_text_font,font);MAP(lv_obj_clear_state,clear_state);MAP(lv_obj_add_state,add_state);
 MAP(lv_img_get_src,image_source);MAP(lv_img_src_get_type,image_type);MAP(lv_img_decoder_get_info,image_info);
 MAP(lv_img_create,make_image);MAP(lv_img_set_src,image_src);MAP(lv_img_set_zoom,zoom);MAP(lv_img_set_pivot,pos);
 MAP(lv_imgbtn_set_src,image_button_src);MAP(lv_obj_set_style_img_recolor,tint);MAP(lv_obj_set_style_img_recolor_opa,tint_opacity);
 MAP(stock_remove_all_styles,clear_styles);MAP(lv_i18n_get_text,translate);
 MAP(lv_line_create,make_line);MAP(lv_line_set_points,line_points);MAP(lv_obj_set_style_line_width,style);MAP(lv_obj_set_style_line_color,color);
 MAP(lv_obj_create,make);MAP(lv_btn_create,make_button);MAP(lv_label_create,make_label);MAP(lv_label_get_text,get_text);MAP(lv_disp_get_default,display);MAP(lv_disp_get_scr_act,active);MAP(lv_disp_get_layer_top,top_layer);MAP(lv_disp_get_layer_sys,sys_layer);MAP(lv_disp_get_inactive_time,inactive);
 MAP(lv_obj_is_valid,live);MAP(lv_obj_get_parent,parent);MAP(lv_obj_get_child,child);MAP(lv_obj_get_child_cnt,count);MAP(lv_obj_get_coords,coords);MAP(lv_obj_get_content_coords,coords);
 MAP(lv_obj_add_flag,flag);MAP(lv_obj_clear_flag,unflag);MAP(lv_obj_has_flag,has);MAP(lv_obj_has_state,has_state);MAP(lv_obj_set_pos,pos);MAP(lv_obj_set_size,size);MAP(lv_obj_del,del);MAP(lv_obj_clean,clean);MAP(lv_obj_add_event_cb,bind);
 MAP(lv_obj_align,align);MAP(lv_obj_get_content_width,width);MAP(lv_obj_get_content_height,height);
 MAP(lv_event_send,event_send);
 MAP(lv_event_get_code,code);MAP(lv_event_get_user_data,userdata);MAP(lv_event_get_target,target);MAP(lv_indev_get_act,indev);MAP(lv_indev_get_point,indev_point);MAP(lv_indev_get_scroll_obj,scroll_obj);
 MAP(lv_obj_set_style_img_opa,style);MAP(lv_obj_set_style_bg_opa,background_opacity);MAP(lv_obj_set_style_clip_corner,clip_corner);MAP(lv_obj_set_style_radius,radius);
 MAP(lv_obj_remove_style,remove_style);MAP(lv_label_set_text,text);MAP(lv_label_set_long_mode,label_mode);MAP(lv_obj_move_to_index,move_to_index);MAP(lv_obj_add_state,one_int);
 MAP(lv_obj_set_scroll_dir,set_dir);MAP(lv_obj_set_scrollbar_mode,one_int);MAP(lv_obj_get_scroll_y,get_scroll);MAP(lv_obj_scroll_to_y,set_scroll);MAP(lv_obj_update_layout,update);
 MAP(lv_obj_set_style_text_color,text_colour);MAP(lv_obj_set_style_text_align,text_alignment);
 MAP(lv_obj_set_style_bg_color,background_colour);MAP(lv_obj_set_style_border_width,border_width);
 for(auto f:{lv_obj_set_style_border_color})if(a==f)return reinterpret_cast<void*>(&fake::color);
 for(auto f:{lv_obj_set_style_pad_top,lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right,lv_obj_set_style_outline_width,lv_obj_set_style_bg_opa,lv_obj_set_style_radius,lv_obj_set_style_text_align,lv_obj_set_style_text_opa,lv_obj_set_style_opa})if(a==f)return reinterpret_cast<void*>(&fake::style);
 throw std::runtime_error("unhandled fake LVGL address");
#undef MAP
}
}}
namespace fake {
// The first live, shown head icon under root (TileArt::head_icon): head 0..3
// the stock circled number image, -1 the struck ring (a box holding a ring
// and a two-point line). Null when there is none.
inline Node*head_icon(Node*root,int head){
 for(const auto&n:nodes){
  if(!n->live)continue;
  bool under=false,shown=true;for(auto*p=n.get();p;p=p->parent){if(p->flags&1)shown=false;if(p==root){under=true;break;}}
  if(!under||!shown)continue;
  if(head>=0&&n->image.find("number_icon_"+std::to_string(head+1)+"_re.bin")!=std::string::npos)return n.get();
  if(head<0&&n->children.size()==2&&n->children[1]->line_point_count==2&&n->children[0]->radius==0x7fff)return n.get();
 }
 return nullptr;
}
// Live, shown labels under root whose text is "Head 1".."Head 4" or "Detached".
inline unsigned head_words(Node*root){
 unsigned count=0;
 for(const auto&n:nodes){
  if(!n->live||!n->is_label)continue;
  bool under=false,shown=true;for(auto*p=n.get();p;p=p->parent){if(p->flags&1)shown=false;if(p==root){under=true;break;}}
  if(under&&shown&&((n->text.size()==6&&n->text.compare(0,5,"Head ")==0)||n->text=="Detached"))++count;
 }
 return count;
}
}
