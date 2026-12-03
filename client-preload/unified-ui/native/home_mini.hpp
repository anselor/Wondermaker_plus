// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "filament_appearance.hpp"
#include "ui/lv.hpp"
#include <map>
#include <array>
namespace wmp_ui { namespace native {
// The stock Home button hosts the replacement indicators and retains its input binding.
class HomeMini {
public:
 ~HomeMini(){clear();}
 // The stock constructor calls its refresh before the page's first paint.
 // Use the already shared UI projection there; never poll the backend here.
 bool attached(void*icon)const{return valid(parent_)&&valid(icon)&&call<void*(*)(void*)>(lv_obj_get_parent)(icon)==parent_;}
 void refresh(void*main,void*first_stock_icon){update(cached_,main,first_stock_icon,false,true);}
 void update(const Json&data,void*main,void*first_stock_icon,bool data_changed=true,bool preparing=false){
  if(data_changed){
   render_pending_=true;
   cached_=Json::object();for(const auto*key:{"fresh","display_fresh","owner","units","sources","heads","candidates","openace_adoption_available"})if(data.contains(key))cached_[key]=data.at(key);
  }
  if(!valid(main)||!valid(first_stock_icon)||!descendant(first_stock_icon,main)){clear();return;}
  if(!preparing&&!shown(main))return; // Retain ownership while a cached page is hidden.

  auto display=call<void*(*)()>(lv_disp_get_default)();auto screen=display?call<void*(*)(void*)>(lv_disp_get_scr_act)(display):nullptr;
  if((!screen||!descendant(main,screen))&&!preparing)return;
  auto parent=call<void*(*)(void*)>(lv_obj_get_parent)(first_stock_icon);
  if(!parent||parent==main){clear();return;}
  Area bounds{},content{};call<void(*)(void*,Area*)>(lv_obj_get_coords)(parent,&bounds);call<void(*)(void*,Area*)>(lv_obj_get_content_coords)(parent,&content);
  int width=bounds.x2-bounds.x1+1,height=bounds.y2-bounds.y1+1;if(width<80||height<35||width>300||height>150){clear();return;}
  const int x=bounds.x1-content.x1,y=bounds.y1-content.y1;
  if(valid(parent_)&&parent==parent_){
   hide_originals(parent);
   if(!render_pending_&&width==width_&&height==height_&&x==x_&&y==y_)return;
  }
  // Reuse the GUI's bounded display freshness for this read-only tile.
  // Action admission still uses the shorter command freshness deadline.
  const bool display_fresh=data.value("display_fresh",data.value("fresh",false));
  const bool stale=!display_fresh||data.value("owner","")=="unknown";
  const auto sources=data.value("sources",Json::array());
  const bool ace=mode_of(data).openace();
  const bool alert=ace&&data.value("openace_adoption_available",!data.value("candidates",Json::array()).empty());
  Json units=Json::array(),external=Json::array();
  if(!stale){
   if(ace)for(const auto&unit:data.value("units",Json::array())){
    if(!unit.value("connected",false))continue;
    const auto id=unit.value("id",std::string());
    const Json fallback={{"color","#555555"}};
    Json slots=Json::array({fallback,fallback,fallback,fallback});
    for(const auto&source:sources)if(source.value("unit","")==id){
     const int slot=source.value("slot",-1);
     if(slot<0||slot>=4)continue;
     if(source.value("present",Json())==Json(false)){slots[slot]=Json();continue;}
     const auto identity=source.value("identity",Json::object());
     slots[slot]={{"color",identity_display_text(identity,"color","#555555")},
                  {"appearance",identity_display_text(identity,"appearance","standard")},
                  {"additional_colors",identity.value("additional_colors",Json::array())}};
    }
    units.push_back(slots);
   }
   const auto heads=data.value("heads",Json::array());
   for(int i=0;i<4;++i){
    const auto id="h"+std::to_string(i);
    const auto head=std::find_if(heads.begin(),heads.end(),[&](const Json&row){return row.value("id","")==id;});
    const auto loaded=head==heads.end()?Json::object():head->value("loaded",Json::object());
    const bool has_external=std::any_of(sources.begin(),sources.end(),[&](const Json&source){
     return external_source(source)&&source.value("head","")==id;
    });
    const auto feed=head==heads.end()?std::string():head->value("feed","");
    const bool ace_assigned=ace&&(feed=="unit"||(feed.empty()&&std::any_of(sources.begin(),sources.end(),[&](const Json&source){
     return ace_source(source)&&source.value("head","")==id;
    })));
    if(!has_external||(ace_assigned&&loaded.value("source",Json())!="external:"+id))continue;
    const auto identity=loaded.value("identity",Json::object());
    external.push_back({{"id",id},{"state",loaded.value("state","unknown")},{"identity",{
     {"color",identity_display_text(identity,"color","#888888")},
     {"appearance",identity_display_text(identity,"appearance","standard")},
     {"additional_colors",identity.value("additional_colors",Json::array())}}}});
   }
  }
  Json signature={{"stale",stale},{"units",units},{"external",external},{"alert",alert},{"width",width},{"height",height}};
  render_pending_=false;
  if(valid(parent_)&&parent==parent_&&x==x_&&y==y_&&signature.dump()==signature_)return;
  if(!valid(parent_)||parent!=parent_){
   clear();
   if(!call<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(parent,&deleted,33,this))return;
   parent_=parent;
   hide_originals(parent);
  }else{
   for(const auto&item:decorations_)if(valid(item.second))call<void(*)(void*,unsigned)>(lv_obj_add_flag)(item.second,1);
  }
  signature_=signature.dump();width_=width;height_=height;x_=x;y_=y;
  if(stale){label(parent_,"status","Status\nunavailable",3,5,width-6,height-10);return;}
  const bool stack_external=!units.empty()&&!external.empty();
  const int external_width=stack_external?std::min(24,width/4):width;
  const int ace_width=stack_external?width-external_width:width;
  if(!units.empty()){
   // Leave enough width for four slots in every ACE outline.
   const int cols=std::min<int>(units.size(),std::min(4,std::max(1,(ace_width-8)/24)));
   const int rows=units.size()>std::size_t(cols)?2:1;
   const auto shown=std::min<std::size_t>(units.size(),cols*rows);
   const int cellw=(ace_width-8)/cols,cellh=(height-12)/rows;
   for(std::size_t i=0;i<shown;++i){
    const auto&unit=units[i];
    const int x=4+int(i%cols)*cellw,y=6+int(i/cols)*cellh;
    auto*outline=box(parent_,"unit:"+std::to_string(i),x,y,cellw-3,std::max(4,cellh-3),0xff33373c);
    lv::style_value(outline,lv_obj_set_style_border_width,1);
    color(outline,lv_obj_set_style_border_color,0xffaaaaaa);
    const int slot_width=std::max(1,(cellw-9)/4);
    for(int slot=0;slot<4;++slot){
     const auto&identity=unit.at(slot);
     const auto key="slot:"+std::to_string(i)+":"+std::to_string(slot);
     const int slot_w=std::max(1,slot_width-1),slot_h=std::max(2,cellh-9);
     auto*indicator=box(outline,key,3+slot*slot_width,3,slot_w,slot_h,
      identity.is_null()?0:parse(identity.value("color","#555555")));
     if(identity.is_null()){
      lv::style_value(indicator,lv_obj_set_style_bg_opa,0);
      lv::style_value(indicator,lv_obj_set_style_border_width,1);
      color(indicator,lv_obj_set_style_border_color,0xffaaaaaa);
      empty_mark(indicator,key,i*4+slot,slot_w,slot_h);
     }else{
      const auto tiles=filament_appearance_tiles(identity,slot_w,slot_h);
      if(!tiles.empty())clip_appearance(indicator);
      for(const auto&tile:tiles){
       auto*piece=box(indicator,key+":"+std::to_string(tile.x)+":"+std::to_string(tile.y),tile.x,tile.y,tile.w,tile.h,tile.colour);
       lv::style_value(piece,lv_obj_set_style_radius,0);
      }
     }
    }
   }
   if(units.size()>shown)label(parent_,"overflow","+"+std::to_string(units.size()-shown),ace_width-26,height-19,26,19);
  }
  // External spools use the same loaded, empty and unknown indicators as standalone.
  if(!external.empty()){
   const int count=int(external.size());
   const int cell=(width-10)/4;
   const int top=alert?19:2;
   const int stack_space=height-top-2;
   constexpr int gap=2;
   const int diameter=stack_external
    ?std::max(2,std::min(14,(stack_space-gap*(count-1))/count))
    :std::max(2,std::min(cell-4,height-16));
   const int stack_height=count*diameter+(count-1)*gap;
   const int stack_x=ace_width+(external_width-diameter)/2;
   const int stack_y=top+(stack_space-stack_height)/2;
   for(std::size_t i=0;i<external.size();++i){
    const auto&head=external[i];
    const auto id=head.at("id").get<std::string>(),state=head.at("state").get<std::string>();
    const auto&identity=head.at("identity");
    const auto shade=identity.at("color").get<std::string>();
    const int x=stack_external?stack_x:5+int(i)*cell+(cell-diameter)/2;
    const int y=stack_external?stack_y+int(i)*(diameter+gap):(height-diameter)/2;
    auto*circle=box(parent_,"head:"+id,x,y,diameter,diameter,parse(shade));
    lv::style_value(circle,lv_obj_set_style_radius,diameter/2);
    clip_appearance(circle);
    if(state=="loaded")for(const auto&tile:filament_appearance_tiles(identity,diameter,diameter)){
     auto*piece=box(circle,"appearance:"+id+":"+std::to_string(tile.x)+":"+std::to_string(tile.y),
      tile.x,tile.y,tile.w,tile.h,tile.colour);
     lv::style_value(piece,lv_obj_set_style_radius,0);
    }
    if(state!="loaded"){
     lv::style_value(circle,lv_obj_set_style_bg_opa,0);lv::style_value(circle,lv_obj_set_style_border_width,1);
     color(circle,lv_obj_set_style_border_color,0xff888888);
     if(state!="empty")label(circle,"unknown:"+id,"?",0,0,diameter,diameter);
    }
   }
  }
  if(alert){auto badge=box(parent_,"alert",width-17,0,17,19,0xffed7900);label(badge,"alert-text","!",0,0,17,19);}
 }
 void clear(){
  if(valid(parent_)){
   call<bool(*)(void*,void(*)(void*))>(lv_obj_remove_event_cb)(parent_,&deleted);
   for(const auto&item:decorations_)if(valid(item.second)&&call<void*(*)(void*)>(lv_obj_get_parent)(item.second)==parent_)
    call<void(*)(void*)>(lv_obj_del)(item.second);
  }
  restore_originals();
  reset();
 }
private:
 bool render_pending_=false;
 Json cached_=Json{{"fresh",false},{"owner","unknown"}};
 struct Original {void*object;bool hidden;};std::vector<Original>originals_;void*originals_parent_=nullptr;int width_=0,height_=0,x_=0,y_=0;
 // Covered stock feeder icons can be animated. Keep them hidden, rather than
 // merely painting over them, so their animation cannot keep dirtying our UI.
 void hide_originals(void*parent){
  if(originals_parent_!=parent){restore_originals();originals_parent_=parent;}
  const auto count=call<unsigned(*)(void*)>(lv_obj_get_child_cnt)(parent);
  for(unsigned i=0;i<count&&i<32;++i){
   auto*child=call<void*(*)(void*,int)>(lv_obj_get_child)(parent,int(i));
   if(!valid(child)||std::any_of(decorations_.begin(),decorations_.end(),[child](const std::pair<const std::string,void*>& item){return item.second==child;}))continue;
   const auto found=std::find_if(originals_.begin(),originals_.end(),[child](const Original&o){return o.object==child;});
   const bool hidden=call<bool(*)(void*,unsigned)>(lv_obj_has_flag)(child,1);
   if(found==originals_.end()){
    if(!call<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(child,&original_deleted,33,this))continue;
    originals_.push_back({child,hidden});
   }
   if(!hidden)call<void(*)(void*,unsigned)>(lv_obj_add_flag)(child,1);
  }
 }
 void restore_originals(){
  auto saved=std::move(originals_);auto*parent=originals_parent_;originals_parent_=nullptr;
  for(const auto&o:saved)if(valid(o.object)&&call<void*(*)(void*)>(lv_obj_get_parent)(o.object)==parent&&
      call<bool(*)(void*,void(*)(void*))>(lv_obj_remove_event_cb)(o.object,&original_deleted)){
   if(call<bool(*)(void*,unsigned)>(lv_obj_has_flag)(o.object,1)!=o.hidden)
    call<void(*)(void*,unsigned)>(o.hidden?lv_obj_add_flag:lv_obj_clear_flag)(o.object,1);
  }
 }
 static void original_deleted(void*event)noexcept{auto*self=static_cast<HomeMini*>(call<void*(*)(void*)>(lv_event_get_user_data)(event));if(!self)return;
  auto*object=call<void*(*)(void*)>(lv_event_get_target)(event);
  self->originals_.erase(std::remove_if(self->originals_.begin(),self->originals_.end(),[object](const Original&o){return o.object==object;}),self->originals_.end());
 }
 struct Point{short x,y;};
 std::array<std::array<Point,2>,32> empty_points_{};
 void empty_mark(void*parent,const std::string&key,std::size_t index,int width,int height){
  if(width<3||height<3)return;
  auto&line=decorations_[key+":empty"];
  if(!valid(line))line=call<void*(*)(void*)>(lv_line_create)(parent);
  if(!valid(line))return;
  auto&points=empty_points_[index]; // LVGL retains the coordinates.
  points={Point{0,short(height-3)},Point{short(width-3),0}};
  call<void(*)(void*,unsigned)>(lv_obj_clear_flag)(line,1);
  call<void(*)(void*,unsigned)>(lv_obj_clear_flag)(line,2);
  call<void(*)(void*,int,int)>(lv_obj_set_pos)(line,0,0);
  lv::style_value(line,lv_obj_set_style_line_width,1);
  color(line,lv_obj_set_style_line_color,0xffaaaaaa);
  call<void(*)(void*,const Point*,std::uint16_t)>(lv_line_set_points)(line,points.data(),2);
 }
 struct Area{short x1,y1,x2,y2;};void*parent_=nullptr;std::string signature_;std::map<std::string,void*>decorations_;
 template<class F>static F call(std::uintptr_t p){return lv::fn<F>(p);}
 static bool valid(void*p){return p&&call<bool(*)(void*)>(lv_obj_is_valid)(p);}
 static bool descendant(void*p,void*ancestor){return lv::inside(p,ancestor,64);}
 static bool shown(void*p){return lv::shown_chain(p,false);}
 static void color(void*p,std::uintptr_t f,std::uint32_t v){call<void(*)(void*,std::uint32_t,int)>(f)(p,v,0);}
 static std::uint32_t parse(const std::string&s){if(s.size()!=7||s[0]!='#'||s.substr(1).find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos)return 0xff555555;return 0xff000000|std::stoul(s.substr(1),nullptr,16);}
 static void*new_box(void*parent,int x,int y,int w,int h,std::uint32_t shade){auto p=call<void*(*)(void*)>(lv_obj_create)(parent);if(!p)throw std::runtime_error("Home mini allocation failed");
  call<void(*)(void*,void*,unsigned)>(lv_obj_remove_style)(p,nullptr,0);for(unsigned f:{2U,16U})call<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,f);
  for(auto f:{lv_obj_set_style_pad_top,lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(p,f,0);
  call<void(*)(void*,int,int)>(lv_obj_set_pos)(p,x,y);call<void(*)(void*,int,int)>(lv_obj_set_size)(p,w,h);color(p,lv_obj_set_style_bg_color,shade);lv::style_value(p,lv_obj_set_style_bg_opa,255);lv::style_value(p,lv_obj_set_style_radius,2);return p;}
 void*box(void*parent,const std::string&key,int x,int y,int w,int h,std::uint32_t shade){
  if(parent==parent_){x+=x_;y+=y_;}
  auto&p=decorations_[key];if(!valid(p))p=new_box(parent,x,y,w,h,shade);
  call<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,1);
  call<void(*)(void*,int,int)>(lv_obj_set_pos)(p,x,y);call<void(*)(void*,int,int)>(lv_obj_set_size)(p,w,h);
  color(p,lv_obj_set_style_bg_color,shade);lv::style_value(p,lv_obj_set_style_bg_opa,255);lv::style_value(p,lv_obj_set_style_opa,255);
  lv::style_value(p,lv_obj_set_style_border_width,0);lv::style_value(p,lv_obj_set_style_radius,2);return p;
 }
 void label(void*parent,const std::string&key,const std::string&text,int x,int y,int w,int h){
  if(parent==parent_){x+=x_;y+=y_;}
  auto&p=decorations_[key];if(!valid(p))p=call<void*(*)(void*)>(lv_label_create)(parent);
  call<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,1);call<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
  call<void(*)(void*,int,int)>(lv_obj_set_pos)(p,x,y);call<void(*)(void*,int,int)>(lv_obj_set_size)(p,w,h);
  color(p,lv_obj_set_style_text_color,0xffffffff);lv::style_value(p,lv_obj_set_style_text_align,1);call<void(*)(void*,const char*)>(lv_label_set_text)(p,text.c_str());
 }
 void reset(){parent_=nullptr;signature_.clear();decorations_.clear();width_=height_=x_=y_=0;}
 static void deleted(void*event)noexcept {
  auto*self=static_cast<HomeMini*>(call<void*(*)(void*)>(lv_event_get_user_data)(event));
  if(self&&call<void*(*)(void*)>(lv_event_get_target)(event)==self->parent_){
   self->restore_originals();
   self->reset();
  }
 }
};
}}
