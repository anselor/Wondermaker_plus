// Part of native_lifecycle.cpp (included there, one translation unit).
// Filament editor scrolled to the bottom (COLOR-PICKER-CLIP): in Single,
// Gradient (5 colours) and Co-extrusion (3 colours) the last row, the notice
// under the form, is fully visible.
//
// Real LVGL: a scroll container's content height is its lowest child's
// bottom plus its bottom padding (0 here: stock_dialog_backdrop), and a label
// draws its text clipped to its own box. The fake does neither, so the check
// below computes both.

struct EditorScrollCheck {int content=0,visible=0,scroll=0;bool clipped=false;std::string clipped_text;};

static EditorScrollCheck editor_scrolled_to_bottom(fake::Node*host,fake::Node*pane){
 EditorScrollCheck r;r.visible=pane->h;
 for(auto*c:pane->children)if(c->live&&!(c->flags&1))r.content=std::max(r.content,c->y+c->h);
 r.scroll=std::max(0,r.content-r.visible);
 assert(r.scroll==0||(pane->flags&16)); // Scrollable whenever it overflows.
 for(auto*c:pane->children){
  if(!c->live||(c->flags&1))continue;
  // Every child's box is inside the visible area at the bottom scroll.
  assert(c->y+c->h-r.scroll<=r.visible);
  if(!c->is_label||c->text.empty())continue;
  int px=16,line=0;fake::label_font(c->font_address,px,line);
  const bool wrap=c->label_long_mode<=0&&c->width_fixed;
  const int text=line*fake::label_lines(c->text,wrap?std::max(1,c->w*2/px):1<<20);
  if(text>c->h){r.clipped=true;r.clipped_text=c->text;}
 }
 // Nothing pressable over the pane's visible area: the pane is the host's
 // only shown child (no footer or sibling overlays the scrolled rows).
 for(auto*s:host->children)if(s!=pane&&s->live&&!(s->flags&1)){
  const bool overlaps=s->y<pane->y+pane->h&&s->y+s->h>pane->y&&s->x<pane->x+pane->w&&s->x+s->w>pane->x;
  assert(!overlaps);
 }
 return r;
}

static void editor_scroll_tests(const Json&fixture){
 auto data=fixture;data["owner"]="standalone";data["fresh"]=true;
 const std::string head="h0";
 data["sources"]=Json::array({{{"id","external:h0"},{"kind","external"},{"head",head},{"label","External"},{"name","External"},
  {"available",true},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#ff0000"}}}}});
 for(auto&entry:data["heads"])if(entry.value("id","")==head)entry["loaded"]={{"state","empty"}};
 struct Mode{const char*appearance;unsigned extra;};
 for(const auto mode:{Mode{"standard",0},Mode{"gradient",4},Mode{"co-extrusion",2}}){
  for(const bool catalogue:{false,true}){
   auto view_data=data;
   if(catalogue)view_data["filament_catalogue"]=Json::array({{{"name","Generic PLA"},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#ffffff"}}}}});
   else view_data["filament_catalogue"]=Json::array();
   auto*host=fake::make(fake::screen);host->w=670;host->h=340;
   StockAceFilaments editor;editor.mount(host);editor.update(view_data,head,670,340);
   assert(editor.open_head_identity(head));editor.update(view_data,head,670,340);
   fake::Node*appearance=nullptr;
   for(const auto&n:fake::nodes)if(n->live&&n->options=="Standard\nTranslucent\nGradient\nCo-extrusion")
    for(auto*p=n->parent;p;p=p->parent)if(p==host)appearance=n.get();
   assert(appearance);
   const unsigned index=std::string(mode.appearance)=="gradient"?2:std::string(mode.appearance)=="co-extrusion"?3:0;
   fake::send(appearance,31);appearance->selected=index;fake::send(appearance,28);
   editor.update(view_data,head,670,340);
   const char*colours[]={"#111111","#222222","#333333","#444444"};
   editor.colour_draft("external:h0","#00ff00");
   for(unsigned i=0;i<mode.extra;++i)editor.additional_colour_draft("external:h0",i,colours[i]);
   editor.update(view_data,head,670,340);
   assert(editor.draft_identity().value("appearance","")==mode.appearance);
   assert(editor.draft_identity().value("additional_colors",Json::array()).size()==mode.extra);
   fake::Node*pane=nullptr;for(auto*c:host->children)if(c->live&&c->dir==12)pane=c;
   assert(pane);
   // The notice is the last row; at the most colours "+" is gone, Remove stays.
   fake::Node*last=nullptr;for(auto*c:pane->children)if(c->live&&!(c->flags&1)&&(!last||c->y+c->h>last->y+last->h))last=c;
   assert(last&&last->text=="Unsaved changes\nBack discards unsaved changes.");
   bool plus=false,remove=false;
   for(auto*c:pane->children)if(c->live&&!c->children.empty()){plus|=c->children[0]->text=="+";remove|=c->children[0]->text=="Remove";}
   assert(!plus&&remove==(mode.extra>0));
   const auto check=editor_scrolled_to_bottom(host,pane);
   if(check.clipped)std::fprintf(stderr,"editor scroll %s%s: content %d visible %d, text cut off: %s\n",
    mode.appearance,catalogue?" with profile":"",check.content,check.visible,check.clipped_text.c_str());
   assert(!check.clipped);
   fake::del(host);
  }
 }
}
