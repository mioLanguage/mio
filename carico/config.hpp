#ifndef CARICO_CONFIG_HPP
#define CARICO_CONFIG_HPP
#include"util.hpp"
#include"vendor/toml.hpp"

namespace carico{
struct Dependency{
	string name;
	string version;
};
struct BinaryTarget{
	string name;
	string path;
};
struct ProjectConfig{
	string name;
	string version;
	vector<Dependency> deps;
	vector<BinaryTarget> bins;
};
// 读取并解析 toml 文件，失败返回 false 并设置 err。
static bool parse_toml_file(const string& path,toml::table& root,string& err){
	toml::parse_result res=toml::parse(read_file(path));
	if(res.failed()){
		err="failed to parse "+path+": "+string(res.error().description());
		return false;
	}
	root=std::move(res).table();
	return true;
}
// 读取 carico.toml。不存在则返回空配置（不报错）。
static bool read_config(const string& path,ProjectConfig& cfg,string& err){
	cfg=ProjectConfig();
	if(!file_exists(path))return true;
	toml::table root;
	if(!parse_toml_file(path,root,err))return false;
	if(auto pkg=root["package"].as_table()){
		if(auto v=pkg->get("name");v&&v->is_string())cfg.name=v->value<string>().value_or("");
		if(auto v=pkg->get("version");v&&v->is_string())cfg.version=v->value<string>().value_or("");
	}
	if(auto deps=root["dependencies"].as_table()){
		for(auto& [k,v]:*deps){
			Dependency d;
			d.name=string(k);
			if(v.is_string())d.version=v.value<string>().value_or("");
			else if(v.is_table()){
				if(auto vv=v.as_table()->get("version");vv&&vv->is_string())
					d.version=vv->value<string>().value_or("");
			}
			if(!d.name.empty())cfg.deps.push_back(d);
		}
	}
	if(auto bins=root["bin"].as_array()){
		for(auto& value:*bins){
			auto bin=value.as_table();
			if(!bin)continue;
			BinaryTarget target;
			if(auto v=bin->get("name");v&&v->is_string())target.name=v->value<string>().value_or("");
			if(auto v=bin->get("path");v&&v->is_string())target.path=v->value<string>().value_or("");
			if(target.name.empty()||target.path.empty()){
				err="each [[bin]] in "+path+" must define non-empty name and path";
				return false;
			}
			cfg.bins.push_back(std::move(target));
		}
	}
	return true;
}
// 添加/更新一个依赖到 carico.toml，保留其余内容。
static bool add_dependency_to_config(const string& path,const string& name,const string& version,string& err){
	toml::table root;
	if(file_exists(path)){
		if(!parse_toml_file(path,root,err))return false;
	}
	if(!root.contains("package")){
		toml::table pkg;
		pkg.insert_or_assign("name","");
		pkg.insert_or_assign("version","0.1.0");
		root.insert_or_assign("package",pkg);
	}
	toml::table deps;
	if(auto existing=root["dependencies"].as_table())deps=*existing;
	deps.insert_or_assign(name,version);
	root.insert_or_assign("dependencies",deps);
	std::ostringstream ss;
	ss<<root;
	return write_file(path,ss.str());
}
static bool remove_dependency_from_config(const string& path,const string& name,string& err){
	if(!file_exists(path)){err="carico.toml not found";return false;}
	toml::table root;
	if(!parse_toml_file(path,root,err))return false;
	if(auto deps=root["dependencies"].as_table()){
		toml::table nd=*deps;
		nd.erase(name);
		root.insert_or_assign("dependencies",nd);
	}
	std::ostringstream ss;
	ss<<root;
	return write_file(path,ss.str());
}
}

#endif