// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "bed_screw_arrow_art.hpp"
#include "ui/figure.hpp"
#include "ui/form_page.hpp"
#include "ui/surface.hpp"
#include "../model.hpp"
#include "../screen_log.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>

namespace wmp_ui { namespace native {

// Stock 1.1.13 screw order is front right, front left, rear left, rear right.
// The backend verifies the configured positions before publishing a result.
// screws_tilt_adjust reports "HH:MM": minutes on a clock face, 60 to a full
// turn. Shown as a fraction of a turn with degrees (the direction is a drawn
// arrow).
// Under 5 clock minutes (30 degrees, about 0.04 mm on an M3 screw) is
// smaller than a turn a person can make by hand, so it needs no adjustment.
constexpr int kMinTurnMinutes=5;
inline std::string bed_screw_turn(const std::string&turns){
 int hours=0,minutes=0;
 if(std::sscanf(turns.c_str(),"%d:%d",&hours,&minutes)!=2||hours<0||minutes<0||minutes>59)return turns;
 const int total=hours*60+minutes,degrees=total*6,eighths=(total*2+7)/15;
 if(total<kMinTurnMinutes)return "No adjustment";
 if(degrees<45)return std::to_string(degrees)+"\xc2\xb0";
 static const char*parts[]={"","1/8","1/4","3/8","1/2","5/8","3/4","7/8"};
 std::string amount=eighths>=8?std::to_string(eighths/8):"";
 if(eighths%8)amount+=(amount.empty()?"":" ")+std::string(parts[eighths%8]);
 return amount+(eighths>8?" turns (":" turn (")+std::to_string(degrees)+"\xc2\xb0)";
}
// The turn arrow image for a direction: CW, CCW, or nullptr for none.
inline const void*bed_screw_arrow(const std::string&direction){
 return direction=="CW"?static_cast<const void*>(&bed_screw_arrow_clockwise)
       :direction=="CCW"?static_cast<const void*>(&bed_screw_arrow_counter):nullptr;
}
// Every non-reference screw needs at most one clock minute.
inline bool bed_screws_level(const Json&rows){
 if(!rows.is_array()||rows.empty())return false;
 for(const auto&row:rows)if(row.is_object()&&!row.value("reference",false)&&!row.value("failed",false)&&bed_screw_turn(row.value("turns",""))!="No adjustment")return false;
 return true;
}
class StockBedLevel {
 // Header actions, right to left: MEASURE (MEASURE AGAIN after a result),
 // HEAT, and CLOSE, CONTINUE or DONE. While moving, STOP takes the leftmost
 // place and the others are hidden: a doubled tap on MEASURE or HEAT must
 // not stop the run it just started.
 static constexpr int kActionW=140,kAgainW=170,kHeatW=100,kLeftW=130,kActionH=ActionBar::default_height;
 FormPage form_;Figure plate_;
 void*message_=nullptr;
 // Per corner: name, result, probe spread, and the turn arrow image.
 std::array<void*,4> corners_{},details_{},spreads_{};
 std::array<void*,4> arrows_{};
 std::array<int,4> detail_x_{},detail_y_{};
 static constexpr int kArrow=bed_screw_arrow_size,kArrowGap=8;
 std::string measure_name_,left_name_;
 bool others_=false;
 Json rendered_;
 void forget(){message_=nullptr;corners_={};details_={};spreads_={};arrows_={};measure_name_.clear();left_name_.clear();rendered_=Json();plate_.forget();}
 // state: "" before any run, a result state, or a moving state.
 void actions(const std::string&state,bool fresh){
  const bool moving=state=="preparing"||state=="measuring"||state=="stopping"||state=="heating";
  const bool complete=state=="complete";
  measure_name_="MEASURE";
  left_name_=moving?"STOP":others_?"CONTINUE":complete?"DONE":"CLOSE";
  const auto caption=complete?std::string("MEASURE AGAIN"):measure_name_;
  form_.actions({ActionBar::Action("measure",caption,fresh,!moving,complete?kAgainW:kActionW),
                 ActionBar::Action("heat","HEAT",fresh,!moving&&!complete&&state!="cleaning",kHeatW),
                 ActionBar::Action("left",left_name_,!moving||state!="stopping",true,kLeftW)});
 }
public:
 std::function<void(const std::string&)>dispatch;
 StockBedLevel(){
  form_.action=[this](const std::string&id){
   if(!dispatch)return;
   if(id=="measure")dispatch(measure_name_);else if(id=="heat")dispatch("HEAT");else if(id=="left")dispatch(left_name_);
  };
  form_.deleted=[this]{forget();};
 }
 StockBedLevel(const StockBedLevel&)=delete;
 StockBedLevel&operator=(const StockBedLevel&)=delete;
 bool open()const{return form_.active();}
 void dismiss(){form_.close();forget();}
 // Other Maintenance items wait behind tramming: the left action is
 // CONTINUE instead of CLOSE or DONE.
 void sequence(bool others){if(others_!=others){others_=others;rendered_=Json();}}
 bool sequence()const{return others_;}
 // Over the parent's content area.
 bool create(void*parent){
  surface::Area area;area.parent=parent;
  if(stock_object_valid(parent)){
   area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  }
  return create(area);
 }
 // On a surface (normally the tab pane): the title and header actions, the
 // message, the build plate with one caption per screw, and "Front of
 // printer" below the plate.
 bool create(const surface::Area&area){
  dismiss();if(!stock_object_valid(area.parent))return false;
  const int w=area.w,h=area.h;
  if(w<580||h<330)return false;
  FormLayout layout;
  layout.background=lv::theme::card;
  layout.title_x=16;layout.title_y=8;layout.title_reserve=410;layout.title_h=34;
  layout.rule=false;
  layout.bar_inset=8;layout.bar_y=0;layout.action_w=kActionW;layout.action_h=kActionH;layout.action_gap=ActionBar::gap;
  layout.top_layers=true; // The runtime opens it on the system layer.
  if(!form_.open(area,layout))return false;
  form_.title("Bed tramming");
  actions("",true);
  message_=form_.add(FieldRow::note("message","",16,kActionH+8,w-32,2*MyriadPro_Regular_22_line_height,lv::theme::font_large));
  const int plate_w=w-32,plate_h=h-163,column=plate_w/2,row=plate_h/2;
  if(!message_||!form_.action_button("measure")||!form_.action_button("left")||!plate_.open(form_.root(),16,118,plate_w,plate_h)
     ||!plate_.rect(0,0,plate_w,plate_h,0xff27282bU)){dismiss();return false;}
  const int xs[]={column+12,12,12,column+12},ys[]={row+6,row+6,6,6};
  constexpr int line=MyriadPro_Regular_22_line_height;
  for(unsigned i=0;i<corners_.size();++i){
   corners_[i]=plate_.caption(xs[i],ys[i],column-20,line,"",lv::theme::font_large);
   detail_x_[i]=xs[i];detail_y_[i]=ys[i]+line;
   details_[i]=plate_.caption(xs[i],ys[i]+line,column-20-kArrow-kArrowGap,line,"",lv::theme::font_large);
   spreads_[i]=plate_.caption(xs[i],ys[i]+2*line,column-20,line,"",lv::theme::font_large);
   arrows_[i]=plate_.image(bed_screw_arrow("CW"),xs[i],ys[i]+line+(line-kArrow)/2,kArrow,kArrow);
   if(!arrows_[i]){dismiss();return false;}
   lv::hidden(arrows_[i],true);
   if(!details_[i]||!spreads_[i]){dismiss();return false;}
  }
  if(!form_.add(FieldRow::note("front","Front of printer",16,h-34,w-32,28,lv::theme::font_large))){dismiss();return false;}
  for(auto*node:corners_)if(!node){dismiss();return false;}
  return true;
 }
 void update(const Json&view){
  if(!open()||rendered_==view)return;
  rendered_=view;
  const auto state=view.value("state","");
  const bool fresh=view.value("fresh",false);
  actions(state,fresh);
  const int head_index=view.value("head",-1);
  const std::string head=head_index>=0&&head_index<4?"Head "+std::to_string(head_index+1):"the probing head";
  auto message=view.value("message","");
  if(message.empty()){
   std::string unsteady;
   if(state=="complete"){
    const char*names[]={"Front right","Front left","Rear left","Rear right"};
    for(const auto&row:view.value("rows",Json::array())){
     const int corner=row.is_object()?row.value("corner",-1):-1;
     if(corner>=0&&corner<4&&row.value("failed",false))unsteady+=(unsteady.empty()?"":", ")+std::string(names[corner]);
    }
   }
   if(!unsteady.empty())message=unsteady+": no steady reading. Clean the nozzle and measure again."
     +(view.value("lowered",false)?" The bed is lowered so the other screws can be turned.":"");
   else if(state=="complete")message=view.value("lowered",false)
     ?"The bed is lowered. Remove the plate, turn each screw as shown, refit the plate, then tap MEASURE AGAIN."
     :bed_screws_level(view.value("rows",Json::array()))?"No screw needs turning."
     :"Turn each screw as shown, then measure again. The reference screw stays as it is.";
   else if(state=="measuring")message="Measuring screw "+std::to_string(view.value("point",0))+" of 4";
   else if(state=="heating")message=head_index>=0?"Heating "+head+" at the front for cleaning":"Preparing the printer";
   else if(state=="cleaning")message="Scrub the "+head+" nozzle with a brass brush, clear the plate, then tap MEASURE.";
   else if(state=="cooled")message=head+" cooled after 10 minutes. Tap HEAT to heat it again, or MEASURE.";
   else if(state=="preparing")message="Preparing the printer";
   else if(state=="stopping")message="Stopping after the current move";
   else message="Tap HEAT and scrub the hot nozzle with a brass brush. If it is already clean, clear the plate and tap MEASURE.";
  }
  const auto failed_corner=view.value("corner",Json());
  if(state=="failed"&&failed_corner.is_string())message+="\nLast measured screw: "+failed_corner.get<std::string>();
  lv::text(message_,message);
  const bool complete=state=="complete";
  const auto rows=view.value(complete?"rows":"unstable",Json::array());
  const char*corners[]={"Front right","Front left","Rear left","Rear right"};
  for(std::size_t i=0;i<corners_.size();++i){
   std::string detail,spread_text,direction;
   if(fresh&&rows.is_array()&&((complete&&rows.size()==4)||state=="failed")){
    for(const auto&result:rows){
     if(!result.is_object()||result.value("corner",-1)!=int(i))continue;
     if(!complete||result.value("failed",false))detail="Inconsistent readings";
     else if(result.value("reference",false))detail="Reference";
     else{
      detail=bed_screw_turn(result.value("turns",""));
      const auto sign=result.value("direction","");
      if(detail!="No adjustment"&&(sign=="CW"||sign=="CCW"))direction=sign;
     }
     const auto spread=result.find("repeatability");
     if(spread!=result.end()&&spread->is_number()){
      const double mm=spread->get<double>();
      if(std::isfinite(mm)&&mm>=0){
       char caption[48];
       std::snprintf(caption,sizeof(caption),"Probe spread %.3f mm",mm);
       spread_text=caption;
      }
     }
     break;
    }
   }
   lv::text(corners_[i],corners[i]);lv::text(details_[i],detail);lv::text(spreads_[i],spread_text);
   const auto*arrow=bed_screw_arrow(direction);
   if(arrow)lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(arrows_[i],arrow);
   lv::hidden(arrows_[i],!arrow);
   lv::align(details_[i],1,detail_x_[i]+(arrow?kArrow+kArrowGap:0),detail_y_[i]);
  }
 }
};
}}
