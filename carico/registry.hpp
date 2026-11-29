#ifndef CARICO_REGISTRY_HPP
#define CARICO_REGISTRY_HPP
#include"util.hpp"
#include"http.hpp"
#include"vendor/json.hpp"
using nlohmann::json;

namespace carico{
static const string DEFAULT_REGISTRY="https://miolanguage.github.io/mp/packages/";
struct Dep{
	string name;
	string req;
};
struct SubPkg{
	string name;
};
struct PackageVersion{
	string name;
	string version;
	string url;
	string sha256;
	bool yanked=false;
	string mio_version;
	vector<Dep> deps;
	vector<SubPkg> subp;
};
// 读取配置文件中的 registry 字段，不存在返回空。
static string config_registry_url(){
	string cfg=read_file(carico_config_json_path());
	if(cfg.empty())return "";
	json j;
	try{j=json::parse(cfg);}catch(...){return "";}
	if(j.contains("registry")&&j["registry"].is_string())
		return j["registry"].get<string>();
	return "";
}
// 当前生效的镜像地址（环境变量 > 配置文件 > 默认），末尾带 /。
static string registry_base_url(){
	const char* env=getenv("CARICO_REGISTRY");
	if(env&&*env)return norm_url_base(env)+"/";
	string cfg=config_registry_url();
	if(!cfg.empty())return norm_url_base(cfg)+"/";
	return DEFAULT_REGISTRY;
}
static bool set_registry_url(const string& url,string& err){
	string dir=carico_cache_dir();
	if(!make_dirs(dir)){err="cannot create cache dir: "+dir;return false;}
	json root=json::object();
	string cfg=read_file(carico_config_json_path());
	if(!cfg.empty()){
		try{root=json::parse(cfg);}catch(...){root=json::object();}
	}
	root["registry"]=norm_url_base(url);
	return write_file(carico_config_json_path(),root.dump());
}
// 包名分片：winapi -> wi/na/pi/winapi.jsonl
static string shard_path(const string& name){
	string p;
	size_t i=0;
	for(;i+2<=name.size();i+=2)p+=name.substr(i,2)+"/";
	if(i<name.size())p+=name.substr(i)+"/";
	p+=name+".jsonl";
	return p;
}
static string index_url(const string& name){
	return registry_base_url()+shard_path(name);
}
// 字符串替换（用于 _meta.dl 模板中的 {version}）。
static string str_replace(string s,const string& from,const string& to){
	size_t p=0;
	while((p=s.find(from,p))!=string::npos){
		s.replace(p,from.size(),to);
		p+=to.size();
	}
	return s;
}
static bool is_digits(const string& s){
	if(s.empty())return false;
	for(char c:s)if(c<'0'||c>'9')return false;
	return true;
}
// 解析非负整数，非数字或溢出返回 0。
static int parse_int(const string& s){
	if(!is_digits(s))return 0;
	try{return (int)std::stoll(s);}catch(...){return 0;}
}
// 数字字符串比较（去前导零后按长度+字典序），避免溢出。
static int cmp_numeric_str(const string& a,const string& b){
	string x=a,y=b;
	size_t px=x.find_first_not_of('0');x=px==string::npos?"0":x.substr(px);
	size_t py=y.find_first_not_of('0');y=py==string::npos?"0":y.substr(py);
	if(x.size()<y.size())return -1;
	if(x.size()>y.size())return 1;
	if(x<y)return -1;if(x>y)return 1;return 0;
}
// 比较 prerelease 标识符（数字 < 字母，数字按数值，字母按字典序）。
static int cmp_pre_ident(const string& a,const string& b){
	bool da=is_digits(a),db=is_digits(b);
	if(da&&db)return cmp_numeric_str(a,b);
	if(da)return -1;
	if(db)return 1;
	if(a<b)return -1;if(a>b)return 1;return 0;
}
// 语义化版本比较，返回 a<b?-1 : a>b?1 : 0。
static int compare_version(const string& a,const string& b){
	string ac=a,bc=b,apre,bpre;
	auto cut=[](const string& s,string& core,string& pre){
		core=s;pre.clear();
		size_t plus=core.find('+');
		if(plus!=string::npos)core=core.substr(0,plus);
		size_t dash=core.find('-');
		if(dash!=string::npos){pre=core.substr(dash+1);core=core.substr(0,dash);}
	};
	cut(ac,ac,apre);cut(bc,bc,bpre);
	vector<string> acp=split(ac,'.'),bcp=split(bc,'.');
	for(int i=0;i<3;i++){
		long long x=0,y=0;
		if(i<(int)acp.size()&&is_digits(acp[i]))x=std::stoll(acp[i]);
		if(i<(int)bcp.size()&&is_digits(bcp[i]))y=std::stoll(bcp[i]);
		if(x<y)return -1;if(x>y)return 1;
	}
	if(apre.empty()&&bpre.empty())return 0;
	if(apre.empty())return 1;
	if(bpre.empty())return -1;
	vector<string> ap=split(apre,'.'),bp=split(bpre,'.');
	size_t n=std::min(ap.size(),bp.size());
	for(size_t i=0;i<n;i++){
		int c=cmp_pre_ident(ap[i],bp[i]);
		if(c)return c;
	}
	if(ap.size()<bp.size())return -1;
	if(ap.size()>bp.size())return 1;
	return 0;
}
// 解析 crates.io 风格的 .jsonl 稀疏索引，返回该包的所有版本。
static vector<PackageVersion> parse_index(const string& content){
	vector<PackageVersion> out;
	string dl_template;
	std::istringstream ss(content);
	string line;
	while(std::getline(ss,line)){
		line=trim(line);
		if(line.empty())continue;
		json j;
		try{j=json::parse(line);}catch(...){continue;}
		if(j.contains("_meta")&&j["_meta"].is_object()){
			auto& m=j["_meta"];
			if(m.contains("dl")&&m["dl"].is_string())dl_template=m["dl"].get<string>();
			continue;
		}
		PackageVersion pv;
		if(j.contains("name")&&j["name"].is_string())pv.name=j["name"].get<string>();
		if(j.contains("vers")&&j["vers"].is_string())pv.version=j["vers"].get<string>();
		if(j.contains("cksum")&&j["cksum"].is_string())pv.sha256=to_lower(j["cksum"].get<string>());
		if(j.contains("yanked")&&j["yanked"].is_boolean())pv.yanked=j["yanked"].get<bool>();
		if(j.contains("mio_version")&&j["mio_version"].is_string())pv.mio_version=j["mio_version"].get<string>();
		if(j.contains("deps")&&j["deps"].is_object()){
			for(auto& [k,v]:j["deps"].items()){
				if(v.is_string())pv.deps.push_back({k,v.get<string>()});
			}
		}
		if(j.contains("subp")&&j["subp"].is_object()){
			for(auto& [k,v]:j["subp"].items()){
				pv.subp.push_back({k});
			}
		}
		if(pv.name.empty()||pv.version.empty())continue;
		if(!dl_template.empty())pv.url=str_replace(dl_template,"{version}",pv.version);
		else pv.url=registry_base_url()+pv.name+"/"+pv.name+"-"+pv.version+".miopkg";
		out.push_back(pv);
	}
	return out;
}
// 下载并解析某包的索引（仅内存解析，不落盘）。
static bool fetch_index(const string& name,vector<PackageVersion>& out,string& err){
	string url=index_url(name);
	HttpResponse r=http_get(url);
	if(!r.err.empty()){
		err="failed to fetch "+url+": "+r.err;
		return false;
	}
	if(r.code==404){
		err="package '"+name+"' not found in registry";
		return false;
	}
	if(r.code<200||r.code>=300){
		err="registry returned HTTP "+std::to_string(r.code)+" for "+url;
		return false;
	}
	out=parse_index(r.body);
	if(out.empty()){
		err="no versions found for '"+name+"'";
		return false;
	}
	return true;
}
}

#endif