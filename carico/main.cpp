#include"util.hpp"
#include"http.hpp"
#include"zip.hpp"
#include"registry.hpp"
#include"config.hpp"
#include"lock.hpp"
#include"install.hpp"
#include"build.hpp"
#include"binaries.hpp"
#include<curl/curl.h>

using namespace carico;

static void print_help(const char* prog){
	printf("carico - package manager for Mio\n");
	printf("usage: %s <command> [args]\n\n",prog);
	printf("commands:\n");
	printf("  add <name>[@version] [--force]  add a dependency and install it\n");
	printf("  install [name[@ver]] [--enable sub]... [--enableall] [--force]\n");
	printf("                         install a package standalone, or project deps\n");
	printf("  fetch                  alias of install\n");
	printf("  remove <name>          remove a dependency from carico.toml\n");
	printf("  rm                     alias of remove\n");
	printf("  build [--force] [mioc args] resolve lock, install deps and build (requires carico.toml)\n");
	printf("  run [--force] [mioc args]   resolve lock, install deps, build and run (requires carico.toml)\n");
	printf("  mirror [url]           show or set registry mirror\n");
	printf("  -V, --version          show version\n");
}

static void parse_name_version(const string& arg,string& name,string& version){
	size_t at=arg.find('@');
	if(at==string::npos){name=arg;version="";}
	else{name=arg.substr(0,at);version=arg.substr(at+1);}
}

int main(int argc,char** argv){
	if(argc<2){print_help(argv[0]);return 0;}
	string cmd=argv[1];
	if(cmd=="-V"||cmd=="--version"){printf("carico 0.1.0\n");return 0;}
	if(cmd=="help"||cmd=="-h"||cmd=="--help"){print_help(argv[0]);return 0;}
	curl_global_init(CURL_GLOBAL_DEFAULT);
	int rc=0;
	if(cmd=="add"){
		if(argc<3){printf("error: 'add' requires a package name\n");rc=1;}
		else{
			InstallOptions opt;
			string package_arg;
			bool arg_err=false;
			for(int i=2;i<argc;i++){
				string arg=argv[i];
				if(arg=="--force")opt.force=true;
				else if(!arg.empty()&&arg[0]=='-')arg_err=true;
				else if(package_arg.empty())package_arg=arg;
				else arg_err=true;
			}
			string err;
			if(arg_err||package_arg.empty()){
				printf("error: invalid arguments for 'add'\n");rc=1;
			}else{
				string name,version;
				parse_name_version(package_arg,name,version);
				vector<ResolvedPkg> pkgs;
				string normalized_name=to_lower(trim(name));
				if(!resolve_package_request(normalized_name,version,opt,pkgs,err)){
					printf("error: %s\n",err.c_str());rc=1;
				}else{
					string resolved_version;
					for(const auto& pkg:pkgs)if(pkg.name==normalized_name)resolved_version=pkg.version;
					if(resolved_version.empty()){
						printf("error: failed to resolve '%s'\n",normalized_name.c_str());rc=1;
					}else if(!install_resolved(pkgs,opt,argv[0],err)||
						!add_dependency_to_config("carico.toml",normalized_name,resolved_version,err)){
						printf("error: %s\n",err.c_str());rc=1;
					}else printf("added %s %s\n",normalized_name.c_str(),resolved_version.c_str());
				}
			}
		}
	}else if(cmd=="install"||cmd=="fetch"){
		InstallOptions opt;
		string name,version;
		bool has_name=false,arg_err=false;
		for(int i=2;i<argc;i++){
			string a=argv[i];
			if(a=="--enableall")opt.enable_all=true;
			else if(a=="--force")opt.force=true;
			else if(a=="--enable"){if(i+1<argc)opt.enable.push_back(argv[++i]);else arg_err=true;}
			else if(!a.empty()&&a[0]=='-'){printf("error: unknown option '%s'\n",a.c_str());arg_err=true;}
			else if(!has_name){has_name=true;parse_name_version(a,name,version);}
			else arg_err=true;
		}
		if(arg_err){printf("error: invalid arguments\n");rc=1;}
		else{
			string err;
			if(has_name){
				vector<ResolvedPkg> pkgs;
				if(!resolve_package_request(name,version,opt,pkgs,err)||!install_resolved(pkgs,opt,argv[0],err)){
					printf("error: %s\n",err.c_str());rc=1;
				}
			}else{
				ProjectConfig cfg;
				vector<ResolvedPkg> pkgs;
				if(!read_config("carico.toml",cfg,err)||
					!resolve_config_dependencies(cfg,opt,pkgs,err)||
					!install_resolved(pkgs,opt,argv[0],err)){
					printf("error: %s\n",err.c_str());rc=1;
				}else if(cfg.deps.empty())printf("no dependencies to install\n");
			}
		}
	}else if(cmd=="remove"||cmd=="rm"){
		if(argc<3){printf("error: 'remove' requires a package name\n");rc=1;}
		else{
			string err;
			if(!remove_dependency_from_config("carico.toml",to_lower(trim(argv[2])),err)){printf("error: %s\n",err.c_str());rc=1;}
		}
	}else if(cmd=="build"||cmd=="run"){
		vector<string> mioc_args;
		InstallOptions opt;
		for(int i=2;i<argc;i++){
			string arg=argv[i];
			if(arg=="--force")opt.force=true;
			else mioc_args.push_back(arg);
		}
		if(mioc_args.empty()){printf("error: '%s' requires input files\n",cmd.c_str());rc=1;}
		else{
			string err;
			vector<ResolvedPkg> pkgs;
			ProjectConfig cfg;
			if(!file_exists("carico.toml")){
				printf("error: carico.toml not found; build and run require a project\n");
				rc=1;
			}else if(!read_config("carico.toml",cfg,err)){
				printf("error: %s\n",err.c_str());
				rc=1;
			}else if(!resolve_project(cfg,opt,pkgs,err)||!install_resolved(pkgs,opt,argv[0],err)){
				printf("error: %s\n",err.c_str());
				rc=1;
			}else{
				int sub=carico_build_or_run(cmd,mioc_args,argv[0],err);
				if(sub!=0){if(!err.empty())printf("error: %s\n",err.c_str());rc=sub;}
			}
		}
	}else if(cmd=="mirror"){
		if(argc<3){
			printf("registry: %s\n",registry_base_url().c_str());
		}else{
			string err;
			if(!set_registry_url(argv[2],err)){printf("error: %s\n",err.c_str());rc=1;}
			else printf("registry set to %s\n",registry_base_url().c_str());
		}
	}else{
		printf("error: unknown command '%s'\n",cmd.c_str());
		print_help(argv[0]);
		rc=1;
	}
	curl_global_cleanup();
	return rc;
}