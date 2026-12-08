// Part of native_lifecycle.cpp (included there, one translation unit).
// Shared ui/ components used by the probe editor, Toolhead and About pages.

// ActionBar caption font: Bold 20 by default, a bar may set its own.
void action_bar_font_test(){
 auto*page=fake::make(fake::screen);
 ActionBar plain,small;plain.attach(page,800,0);small.attach(page,800,60,90,40,0,0);small.caption_font(MyriadPro_Regular_16);
 plain.set({{"close","CLOSE"}});small.set({{"save","SAVE"},{"discard","DISCARD",false}});
 auto*close=static_cast<fake::Node*>(plain.button("close"));
 auto*save=static_cast<fake::Node*>(small.button("save"));auto*discard=static_cast<fake::Node*>(small.button("discard"));
 assert(close->children[0]->font_address==MyriadPro_Bold_20);
 assert(save->children[0]->font_address==MyriadPro_Regular_16&&discard->children[0]->font_address==MyriadPro_Regular_16);
 assert(save->x==710&&discard->x==620&&discard->w==90&&discard->h==40&&(discard->state&128));
 fake::del(page);
}
// TextBlock: fixed width, wrapping, content height.
void text_block_test(){
 auto*page=fake::make(fake::screen);
 auto*text=static_cast<fake::Node*>(TextBlock::create(page,8,8,600,MyriadPro_Regular_22,0xffffffffU));
 assert(text&&text->is_label&&text->parent==page&&text->x==8&&text->y==8&&text->w==600&&text->width_fixed);
 assert(text->label_long_mode==0&&text->font_address==MyriadPro_Regular_22&&text->text_color==0xffffffffU&&!text->height_fixed);
 TextBlock::width(text,400);assert(text->w==400);
 fake::del(page);
}
// Figure: transparent, untappable box of rectangles, captions, lines and images.
void figure_test(){
 auto*page=fake::make(fake::screen);Figure figure;
 assert(!figure.rect(0,0,1,1,0)&&!figure.caption(0,0,1,1,"x"));
 assert(figure.open(page,540,44,224,96));
 auto*root=static_cast<fake::Node*>(figure.root());
 assert(root->parent==page&&root->x==540&&root->y==44&&root->w==224&&root->h==96&&root->background_opacity==0&&!(root->flags&2));
 auto*box=static_cast<fake::Node*>(figure.rect(4,45,109,16,0xff84888bU));
 assert(box->parent==root&&box->x==4&&box->y==45&&box->w==109&&box->h==16&&box->background_color==0xff84888bU&&box->background_opacity==255&&!(box->flags&2));
 auto*text=static_cast<fake::Node*>(figure.caption(121,28,103,20,"Paper",MyriadPro_Regular_16,0xffffffffU));
 assert(text->is_label&&text->text=="Paper"&&text->font_address==MyriadPro_Regular_16&&text->text_color==0xffffffffU&&text->x==121&&text->w==103);
 static const Figure::Point tick[]={{2,12},{9,19},{22,4}};
 auto*line=static_cast<fake::Node*>(figure.line(tick,3,96,2,24,24,4,0xff44cc66U));
 assert(line->parent==root&&line->kind=="line"&&line->line_point_count==3&&line->line_color==0xff44cc66U&&line->x==96&&line->y==2&&line->w==24&&line->h==24&&!(line->flags&2));
 auto*image=static_cast<fake::Node*>(figure.image("A:/art.png",0,0,240,124));
 assert(image->parent==root&&image->kind=="image"&&image->image=="A:/art.png"&&image->w==240&&image->h==124&&!(image->flags&2));
 fake::del(page);assert(!figure.active());figure.forget();assert(!figure.root());
 assert(!figure.line(tick,3,0,0,1,1,1,0)&&!figure.image("x",0,0,1,1));
}
// Picture: an image from a source, zoomed about its top-left corner, placed by the caller.
void picture_test(){
 auto*page=fake::make(fake::screen);
 assert(!Picture::create(nullptr,"/tmp/a.png",256,0,0));
 auto*image=static_cast<fake::Node*>(Picture::create(page,"/tmp/a.png",491,16,72));
 assert(image&&image->parent==page&&image->kind=="image"&&image->image=="/tmp/a.png"&&image->zoom_factor==491&&image->x==16&&image->y==72);
 fake::del(page);
}
// SettingsRow: stock list drill-down row with title, value, chevron and separator.
void settings_row_test(){
 auto*list=fake::make(fake::screen);list->w=670;
 const auto r=SettingsRow::create(list,"WonderMaker+","r5",670);
 auto*row=static_cast<fake::Node*>(r.row);auto*title=static_cast<fake::Node*>(r.title);auto*value=static_cast<fake::Node*>(r.value);
 assert(row->parent==list&&row->w==670&&row->h==SettingsRow::height&&row->h>=lv::theme::min_touch&&(row->flags&2));
 assert(title->text=="WonderMaker+"&&title->x==35&&title->y==12&&title->w==250&&title->font_address==MyriadPro_Regular_22&&title->text_color==0xffffffffU);
 assert(value->text=="r5"&&value->x==424&&value->w==196&&value->font_address==MyriadPro_Regular_22);
 assert(row->children.size()==4);
 for(auto*child:row->children)assert(!(child->flags&2));
 auto*chevron=row->children[2];assert(chevron->kind=="line"&&chevron->x==626&&chevron->y==17&&chevron->points.size()==3);
 auto*line=row->children[3];assert(line->x==25&&line->y==0&&line->w==620&&line->h==1&&line->background_opacity==127);
 fake::del(list);
}
// ControlSet: keyed controls in stock content; taps only on enabled, shown
// controls of the mounted content; deleted objects drop out.
void control_set_test(){
 auto*content=fake::make(fake::screen);ControlSet set;std::vector<std::string> pressed;
 set.pressed=[&](const std::string&id){pressed.push_back(id);};
 set.mount(content);
 set.button("load","Load",12,246,180,38);set.label("brand","Generic",20,166,164,22);
 auto*load=static_cast<fake::Node*>(set.widgets("load").first);auto*caption=static_cast<fake::Node*>(set.widgets("load").second);
 assert(load->kind=="button"&&load->parent==content&&load->x==12&&load->y==246&&load->w==180&&load->h==38);
 assert(caption->parent==load&&caption->text=="Load"&&caption->font_address==lv::theme::font_body&&load->styles.size()==2);
 auto*brand=static_cast<fake::Node*>(set.widgets("brand").first);assert(brand==set.widgets("brand").second&&brand->is_label);
 const auto allocations=fake::nodes.size();
 set.button("load","Unload",12,250,180,38);assert(fake::nodes.size()==allocations&&caption->text=="Unload"&&load->y==250);
 set.selection("load",true);assert(load->styles.back()==ControlSet::selected_style);
 set.text_colour("load",lv::theme::accent);assert(caption->text_color==lv::theme::accent);
 fake::send(load,7);assert(pressed==std::vector<std::string>{"load"});
 set.enabled("load",false);fake::send(load,7);assert(pressed.size()==1&&(load->state&128));
 set.enabled("load",true);set.visible("load",false);fake::send(load,7);assert(pressed.size()==1);
 set.visible("load",true);
 auto*other=fake::make(fake::screen);set.mount(other);assert(!set.has("load"));
 fake::send(load,7);assert(pressed.size()==1);
 set.mount(content);set.button("stop","Stop",12,246,180,44);fake::del(static_cast<fake::Node*>(set.widgets("stop").first));assert(!set.has("stop"));
 fake::del(content);fake::del(other);
}
// AppearanceMask: tiles in a round mask, hidden for plain colours, rebuilt only on change.
void appearance_mask_test(){
 auto*content=fake::make(fake::screen);AppearanceMask mask;
 mask.render(content,Json{{"color","#123456"}},36,94,64,64,32);assert(!mask.object());
 const Json gradient={{"color","#123456"},{"appearance","translucent"}};
 mask.render(content,gradient,36,94,64,64,32);
 auto*m=static_cast<fake::Node*>(mask.object());
 assert(m&&m->parent==content&&m->x==36&&m->y==94&&m->w==64&&m->radius==32&&m->clip_corner&&!(m->flags&1)&&!(m->flags&2));
 int covered=0;for(auto*tile:m->children)covered+=tile->w*tile->h;assert(covered==64*64);
 const auto allocations=fake::nodes.size();
 mask.render(content,gradient,36,94,64,64,32);assert(fake::nodes.size()==allocations&&mask.object()==m);
 mask.render(content,Json::object(),36,94,64,64,32);assert(m->flags&1);
 fake::del(content);
}
// Decorations: keyed shapes in a host the view does not own.
void decorations_test(){
 auto*host=fake::make(fake::screen);auto*stock=fake::make(host);
 Decorations d;
 auto*box=static_cast<fake::Node*>(d.box(host,"box",4,6,30,20,0xff123456U));
 assert(box->parent==host&&box->x==4&&box->y==6&&box->w==30&&box->h==20&&box->background_color==0xff123456U);
 assert(box->background_opacity==255&&box->border_width==0&&box->radius==2&&!(box->flags&(1|2|16))&&d.owns(box)&&!d.owns(stock));
 auto*text=static_cast<fake::Node*>(d.label(box,"text","!",0,0,17,19));
 assert(text->is_label&&text->parent==box&&text->text=="!"&&text->text_color==0xffeeeeeeU&&text->text_alignment==1&&!(text->flags&2));
 auto*line=static_cast<fake::Node*>(d.line(box,"line",0,17,27,0,0xffaaaaaaU));
 assert(line->parent==box&&line->line_color==0xffaaaaaaU&&(line->points==std::vector<std::pair<int,int>>{{0,17},{27,0}}));
 const auto allocations=fake::nodes.size();
 d.hide_all();assert((box->flags&1)&&(text->flags&1)&&(line->flags&1)&&!(stock->flags&1));
 assert(d.box(host,"box",8,6,30,20,0xff654321U)==box&&!(box->flags&1)&&box->x==8&&box->background_color==0xff654321U);
 assert(fake::nodes.size()==allocations&&(text->flags&1)&&d.find("text")==text&&!d.find("none"));
 d.remove_children_of(host);assert(!box->live&&!text->live&&!line->live&&stock->live);
 d.forget();assert(!d.find("box"));
 fake::del(host);
}

// "Scroll for more" appears only when the text overflows. The fake measures
// an unsized label as LVGL does: lines times the font's line height, wrapped
// at the label's width.
void progress_scroll_hint_test(){
 auto*page=fake::make(fake::screen);
 auto*label=static_cast<fake::Node*>(fake::make_label(page));fake::font(label,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
 fake::text(label,"One line");fake::update(label);assert(label->h==MyriadPro_Regular_22_line_height);
 fake::text(label,"Two\nlines");fake::update(label);assert(label->h==2*MyriadPro_Regular_22_line_height);
 fake::set_width(label,110);fake::text(label,"ten chars ten chars");fake::update(label);assert(label->h==2*MyriadPro_Regular_22_line_height);
 auto hint=[&](fake::Node*root){for(auto&n:fake::nodes)if(n->live&&n->text=="Scroll for more"){
  bool under=false,shown=true;for(auto*p=n.get();p;p=p->parent){if(p->flags&1)shown=false;if(p==root)under=true;}
  if(under&&shown)return true;}return false;};
 StockProgressPanel panel;assert(panel.attach(page,0,0,800,480));auto*root=static_cast<fake::Node*>(page->children.back());
 panel.update({{"title","Raise bed for clearance"},{"heading","Bed raised 25 mm."},{"instruction","Clear the debris below the bed."}});
 assert(!hint(root)&&panel.content_fits());
 std::string long_text;for(int i=0;i<40;++i)long_text+="This sentence repeats to make the instruction longer than the panel. ";
 panel.update({{"title","Raise bed for clearance"},{"heading","Bed raised 25 mm."},{"instruction",long_text}});
 assert(hint(root)&&!panel.content_fits());
 panel.update({{"title","Raise bed for clearance"},{"heading","Bed raised 25 mm."},{"instruction","Short again."}});
 assert(!hint(root)&&panel.content_fits());
 panel.close();fake::del(page);
}
