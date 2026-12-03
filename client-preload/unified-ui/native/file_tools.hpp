// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "preview.hpp"
#include <cstdio>
#include <functional>
#include <memory>
#include <sstream>
#include <locale>
#include <set>
#include <sys/stat.h>
#include <limits.h>
#include <unistd.h>
#include <fcntl.h>
namespace wmp_ui { namespace native {
inline Json parse_footer_amounts(const std::string& text){
 if(text.size()>1024)return Json();
 Json values=Json::array();
 std::istringstream amounts(text);
 amounts.imbue(std::locale::classic());
 for(;;){
  double n;
  if(!(amounts>>n)||!std::isfinite(n)||n<0||values.size()>=32)return Json();
  values.push_back(n);
  amounts>>std::ws;
  if(amounts.eof())return values;
  if(amounts.get()!=',')return Json();
 }
}

// Orca exports per-tool statistics before or after the configuration block.
inline Json footer_filament_mm(int fd,off_t size,bool&manual_swap){
 // Manual swaps can map several material presets to one physical tool.
 // The executable tool commands, not the preset usage array, identify it.
 char header[8192];
 const auto header_size=std::min<off_t>(size,sizeof(header));
 if(::pread(fd,header,header_size,0)!=header_size)return Json();
 const std::string prefix(header,static_cast<std::size_t>(header_size));
 if(prefix.compare(0,sizeof("; OPENACE_MANUAL_V1_")-1,"; OPENACE_MANUAL_V1_")==0||
    prefix.find("\n; OPENACE_MANUAL_V1_")!=std::string::npos){manual_swap=true;return Json();}
 constexpr off_t limit=256*1024;
 const off_t begin=std::max<off_t>(0,size-limit);
 std::string tail(static_cast<std::size_t>(size-begin),'\0');
 if(::pread(fd,&tail[0],tail.size(),begin)!=static_cast<ssize_t>(tail.size()))return Json();
 std::istringstream lines(tail);
 std::string line;
 if(begin)std::getline(lines,line); // Ignore a partial first line.
 enum class Phase {body,stats,config,done};
 Phase phase=Phase::body;
 Json mm,grams;
 const std::string length_key="; filament used [mm] = ",weight_key="; filament used [g] = ";
 while(std::getline(lines,line)){
  if(!line.empty()&&line.back()=='\r')line.pop_back();
  if(line.empty())continue;
  if(line=="; EXECUTABLE_BLOCK_END"){
   if(phase!=Phase::body)return Json();
   phase=Phase::stats;
  }else if(phase==Phase::body)continue;
  else if(line.front()!=';')return Json();
  else if(line=="; CONFIG_BLOCK_START"){
   if(phase!=Phase::stats)return Json();
   phase=Phase::config;
  }else if(line=="; CONFIG_BLOCK_END"){
   if(phase!=Phase::config)return Json();
   phase=Phase::done;
  }else if(phase==Phase::config){
   for(const auto*setting:{"; enable_manual_filament_swap = ","; manual_filament_change = "}){
    const std::string key=setting;
    if(line.compare(0,key.size(),key)==0){
     const auto value=line.find_first_not_of(" \t",key.size());
     if(value==std::string::npos||line[value]!='0'||line.find_first_not_of(" \t",value+1)!=std::string::npos){manual_swap=true;return Json();}
    }
   }
  }else if(phase==Phase::stats||phase==Phase::done){
   for(const auto*key:{&length_key,&weight_key}){
    if(line.compare(0,key->size(),*key)!=0)continue;
    auto& values=key==&length_key?mm:grams;
    if(!values.is_null())return Json();
    values=parse_footer_amounts(line.substr(key->size()));
    if(values.is_null())return Json();
   }
  }
 }
 if(phase!=Phase::done||mm.is_null())return Json();
 for(std::size_t i=0;i<grams.size();++i)
  if(grams[i]>0&&(i>=mm.size()||mm[i]==0))return Json();
 for(const auto& amount:mm)if(amount>0)return mm;
 return Json();
}
struct NoExplicitPreviewTool : std::runtime_error {
 NoExplicitPreviewTool():std::runtime_error("No explicit tool selection found in the print file"){}
};

inline Json print_file_revision(const struct stat& info){
 return Json::array({info.st_dev,info.st_ino,info.st_size,info.st_mtim.tv_sec,info.st_mtim.tv_nsec});
}
inline Json validated_print_file_revision(const std::string&root,const std::string&file,
 const Json&metadata){
 if(root.empty()||!preview_path(file)||!metadata.is_object()||
    !metadata.value("modified",Json()).is_number())return Json();
 char base[PATH_MAX],path[PATH_MAX];
 if(!::realpath(root.c_str(),base)||!::realpath((root+"/"+file).c_str(),path))return Json();
 const auto prefix=std::string(base)+"/";
 struct stat info{};
 if(std::string(path).compare(0,prefix.size(),prefix)!=0||::stat(path,&info)||!S_ISREG(info.st_mode)
    ||metadata.value("size",Json())!=info.st_size
    ||!(std::abs(metadata.at("modified").get<double>()-(double(info.st_mtim.tv_sec)+double(info.st_mtim.tv_nsec)/1.e9))<=0.000001))
  return Json();
 return print_file_revision(info);
}
inline bool completed_file_matches(const std::string&root,const std::string&file,
 const Json&metadata,const Json&revision){
 return revision.is_array()&&revision.size()==5&&validated_print_file_revision(root,file,metadata)==revision;
}

// Reads the executable tool selections of a print file. Slicer footer or
// Moonraker usage is kept beside them, but never replaces the body scan:
// a hand-edited file can select tools its usage arrays report as unused.
// No inferred default tool or fabricated material/usage values. Runs on the
// cancellable preview worker.
inline Json inspect_file_tools(const std::string&root,const std::string&file,const std::function<bool()>&current,const Json&cached=Json(),unsigned max_tool=3,const Json&metadata_revision=Json()){
 if(!preview_path(file))throw std::runtime_error("Invalid print path");
 char base[PATH_MAX],resolved[PATH_MAX];
 if(!::realpath(root.c_str(),base)||!::realpath((root+"/"+file).c_str(),resolved))throw std::runtime_error("Print file is unavailable");
 const auto prefix=std::string(base)+"/";if(std::string(resolved).compare(0,prefix.size(),prefix)!=0)throw std::runtime_error("Print file is outside the gcode directory");
 const int fd=::open(resolved,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);if(fd<0)throw std::runtime_error("Cannot read print file");
 FILE*opened=::fdopen(fd,"rb");if(!opened){::close(fd);throw std::runtime_error("Cannot read print file");}
 std::unique_ptr<FILE,int(*)(FILE*)>stream(opened,::fclose);
 struct stat before{},after{},path_after{};if(::fstat(::fileno(stream.get()),&before)||!S_ISREG(before.st_mode)||before.st_size<=0)throw std::runtime_error("Print file is not a nonempty regular file");
 const Json binding=Json::array({before.st_dev,before.st_ino,before.st_size,before.st_mtim.tv_sec,before.st_mtim.tv_nsec});
 const bool allow_metadata_only=metadata_revision==binding;
 if(cached.is_object()&&cached.value("filename","")==file&&cached.value("wmp_scan_stat",Json())==binding&&(allow_metadata_only||!cached.value("wmp_footer_checked",false))&&cached.value("wmp_scan_max",3u)==max_tool&&current()){
  if(::stat(resolved,&path_after)||Json::array({path_after.st_dev,path_after.st_ino,path_after.st_size,path_after.st_mtim.tv_sec,path_after.st_mtim.tv_nsec})!=binding)throw std::runtime_error("Print file changed during inspection");
  return cached;
 }
 std::set<unsigned>tools;std::string line;bool comment=false,overflow=false;
 std::string header_comment;unsigned line_number=0;
 Json header_tools=Json::array();
 const std::string filament_header="; filament:";
 auto add_tool=[&](const std::string&index){
  if(index.empty()||index.size()>2||index.find_first_not_of("0123456789")!=std::string::npos||
     (index.size()>1&&index.front()=='0')||unsigned(std::stoi(index))>max_tool)
   throw std::runtime_error("Unsupported tool command; review the sliced tool selection");
  tools.insert(unsigned(std::stoi(index)));
 };
 auto consume=[&]{
  ++line_number;
  if(header_comment.size()<256&&header_comment.compare(0,filament_header.size(),filament_header)==0){
   Json declared=Json::array();
   std::size_t start=filament_header.size();
   for(;;){
    const auto comma=header_comment.find(',',start);
    auto token=header_comment.substr(start,comma==std::string::npos?comma:comma-start);
    const auto first=token.find_first_not_of(" \t\r"),last=token.find_last_not_of(" \t\r");
    if(first==std::string::npos){declared=Json::array();break;}
    token=token.substr(first,last-first+1);
    if(token.size()>2||token.find_first_not_of("0123456789")!=std::string::npos){declared=Json::array();break;}
    declared.push_back(std::stoi(token));
    if(comma==std::string::npos)break;
    start=comma+1;
   }
   header_tools=std::move(declared);
  }
  header_comment.clear();
  auto first=line.find_first_not_of(" \t\r");if(first==std::string::npos){line.clear();return;}
  auto text=line.substr(first);for(char&c:text)if(c>='a'&&c<='z')c=char(c-'a'+'A');
  auto end=text.find_first_of(" \t\r");auto command=text.substr(0,end);
  const bool start_command=command=="START_PRINT"||command=="PRINT_START";
  if(overflow&&(start_command||(command.size()>=2&&command[0]=='T'&&((command[1]>='0'&&command[1]<='9')||command[1]=='{'))))throw std::runtime_error("Cannot inspect an oversized tool selection command");
  if(command.size()>=2&&command[0]=='T'&&((command[1]>='0'&&command[1]<='9')||command[1]=='{')){
   add_tool(command.substr(1));
  }
  if(start_command&&end!=std::string::npos){
   std::size_t at=end;while((at=text.find_first_not_of(" \t\r",at))!=std::string::npos){auto stop=text.find_first_of(" \t\r",at);auto token=text.substr(at,stop==std::string::npos?stop:stop-at);
    if(token.compare(0,13,"INITIAL_TOOL=")==0)add_tool(token.substr(13));
    if(stop==std::string::npos)break;
    at=stop;
   }
  }
  line.clear();
 };
 if(!current())throw std::runtime_error("Preview selection changed");
 bool manual_swap=false;
 auto amounts=max_tool==3?footer_filament_mm(fd,before.st_size,manual_swap):Json();
 const bool use_metadata=allow_metadata_only&&!manual_swap;
 {
 char buffer[65536];for(;;){if(!current())throw std::runtime_error("Preview selection changed");auto count=::fread(buffer,1,sizeof(buffer),stream.get());
  for(std::size_t i=0;i<count;++i){const char c=buffer[i];if(c=='\n'){consume();comment=overflow=false;}
   else if(!comment&&(c==';'||c=='#')){
    comment=true;
    if(line_number<64&&line.find_first_not_of(" \t\r")==std::string::npos)header_comment+=c;
   }else if(!comment){if(line.size()<4096)line+=c;else overflow=true;}
   else if(!header_comment.empty()&&header_comment.size()<256)header_comment+=c;}
  if(count<sizeof(buffer)){if(::ferror(stream.get()))throw std::runtime_error("Print file read failed");break;}
 }
 consume();
 }
 auto same=[&](const struct stat&s){return s.st_dev==before.st_dev&&s.st_ino==before.st_ino&&s.st_size==before.st_size&&s.st_mtim.tv_sec==before.st_mtim.tv_sec&&s.st_mtim.tv_nsec==before.st_mtim.tv_nsec;};
 if(!current()||::fstat(::fileno(stream.get()),&after)||::stat(resolved,&path_after)||!same(after)||!same(path_after))throw std::runtime_error("Print file changed during inspection");
 Json result={{"filename",file},{"size",before.st_size},{"modified",double(before.st_mtim.tv_sec)+double(before.st_mtim.tv_nsec)/1.e9},{"wmp_scan_stat",binding},{"wmp_scan_max",max_tool}};
 Json indices=Json::array();for(auto tool:tools)indices.push_back(tool);
 // Usage arrays alone are accepted only when the body selects no tool.
 if(use_metadata||!amounts.is_null()){
  if(use_metadata)result["wmp_footer_checked"]=true;
  else result["filament_used_mm"]=amounts;
  if(!indices.empty())result["wmp_used_tools"]=indices;
  return result;
 }
 if(tools.empty()&&manual_swap)throw std::runtime_error("Manual swap file has no explicit tool selection");
 if(tools.empty())throw NoExplicitPreviewTool();
 result["wmp_used_tools"]=indices;
 if(manual_swap)result["wmp_manual_swap"]=true;
 auto sorted_header=header_tools;std::sort(sorted_header.begin(),sorted_header.end());
 if(sorted_header==indices)result["wmp_preset_tools"]=std::move(header_tools);
 return result;
}
// Keep preset details only when they describe this same file revision.
inline Json inspected_preview_metadata(Json info,const Json& inspected){
 if(!info.is_object() || info.value("filename",inspected.at("filename"))!=inspected.at("filename")
    ||info.value("size",Json())!=inspected.at("size")
    ||!info.contains("modified")||!info["modified"].is_number()
    ||std::abs(info["modified"].get<double>()-inspected.at("modified").get<double>())>0.000001)
  return inspected;
 try{
  for(const auto*key:{"filament_type","preset_colours","filament_vendor"})metadata_strings(info,key);
 }catch(const std::exception&){return inspected;}
 if(inspected.value("wmp_footer_checked",false)){info.update(inspected);return info;}
 info.erase("filament_used_mm");info.erase("filament_used_g");
 // Preset indices in a manual-swap file are not physical tool identities.
 if(inspected.value("wmp_manual_swap",false))
  for(const auto*key:{"filament_type","preset_colours","filament_vendor"})info.erase(key);

 info.update(inspected);
 if(info.contains("filament_used_mm")){
  const auto count=std::max(metadata_strings(info,"filament_type").size(),metadata_strings(info,"preset_colours").size());
  // Orca finishes the vector at the last extruder used.
  auto& amounts=info["filament_used_mm"];
  while(amounts.size()<count)amounts.push_back(0);
 }
 return info;
}

}}
