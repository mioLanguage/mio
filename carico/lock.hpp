#ifndef CARICO_LOCK_HPP
#define CARICO_LOCK_HPP
#include"util.hpp"
#include"vendor/toml.hpp"

namespace carico{
static string project_lock_path(){
	return "carico.lock";
}
struct LockedDependency{
	string name;
	string version;
};
struct LockedPkg{
	string name;
	string version;
	string sha256;
	string mio_version;
	string url;
	vector<string> subp;
	vector<string> deps;
};
struct LockFile{
	vector<LockedDependency> dependencies;
	vector<LockedPkg> pkgs;
	void upsert(const LockedPkg& p){
		for(auto& e:pkgs)if(e.name==p.name&&e.version==p.version){e=p;return;}
		pkgs.push_back(p);
	}
};
static bool read_lock(const string& path,LockFile& lf,string& err){
	lf=LockFile();
	if(!file_exists(path))return true;
	toml::parse_result res=toml::parse(read_file(path));
	if(res.failed()){
		err="failed to parse "+path+": "+string(res.error().description());
		return false;
	}
	toml::table& root=res.table();
	if(auto arr=root["dependency"].as_array()){
		for(auto& e:*arr){
			if(!e.is_table())continue;
			auto t=e.as_table();
			LockedDependency d;
			if(auto v=t->get("name");v&&v->is_string())d.name=v->value<string>().value_or("");
			if(auto v=t->get("version");v&&v->is_string())d.version=v->value<string>().value_or("");
			if(!d.name.empty())lf.dependencies.push_back(d);
		}
	}
	if(auto arr=root["package"].as_array()){
		for(auto& e:*arr){
			if(!e.is_table())continue;
			auto t=e.as_table();
			LockedPkg p;
			if(auto v=t->get("name");v&&v->is_string())p.name=v->value<string>().value_or("");
			if(auto v=t->get("version");v&&v->is_string())p.version=v->value<string>().value_or("");
			if(auto v=t->get("sha256");v&&v->is_string())p.sha256=v->value<string>().value_or("");
			if(auto v=t->get("mio_version");v&&v->is_string())p.mio_version=v->value<string>().value_or("");
			if(auto v=t->get("url");v&&v->is_string())p.url=v->value<string>().value_or("");
			if(auto v=t->get("subp");v&&v->is_array())
				for(auto& e:*v->as_array())if(e.is_string())p.subp.push_back(e.value<string>().value_or(""));
			if(auto v=t->get("deps");v&&v->is_array())
				for(auto& e:*v->as_array())if(e.is_string())p.deps.push_back(e.value<string>().value_or(""));
			if(!p.name.empty())lf.pkgs.push_back(p);
		}
	}
	return true;
}
static bool write_lock(const string& path,const LockFile& lf,string& err){
	toml::table root;
	toml::array deps;
	for(const auto& d:lf.dependencies){
		toml::table t;
		t.insert_or_assign("name",d.name);
		t.insert_or_assign("version",d.version);
		deps.push_back(t);
	}
	toml::array arr;
	for(const auto& p:lf.pkgs){
		toml::table t;
		t.insert_or_assign("name",p.name);
		t.insert_or_assign("version",p.version);
		t.insert_or_assign("sha256",p.sha256);
		t.insert_or_assign("url",p.url);
		if(!p.mio_version.empty())t.insert_or_assign("mio_version",p.mio_version);
		if(!p.subp.empty()){
			toml::array fa;
			for(const auto& s:p.subp)fa.push_back(s);
			t.insert_or_assign("subp",fa);
		}
		if(!p.deps.empty()){
			toml::array da;
			for(const auto& s:p.deps)da.push_back(s);
			t.insert_or_assign("deps",da);
		}
		arr.push_back(t);
	}
	root.insert_or_assign("dependency",deps);
	root.insert_or_assign("package",arr);
	std::ostringstream ss;
	ss<<root;
	if(!write_file(path,ss.str())){err="cannot write "+path;return false;}
	return true;
}
}

#endif