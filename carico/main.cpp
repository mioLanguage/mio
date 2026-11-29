#include"util.hpp"
#include"http.hpp"
#include"zip.hpp"
#include"registry.hpp"
#include"config.hpp"
#include"lock.hpp"
#include"install.hpp"
#include<curl/curl.h>

using namespace carico;

static void print_help(const char* prog){
	printf("carico - package manager for Mio\n");
	printf("usage: %s <command> [args]\n\n",prog);
	printf("commands:\n");
	printf("  add <name>[@version]   add a dependency and install it\n");
	printf("  install [name[@ver]] [--enable sub]... [--enableall]\n");
	printf("                         install deps from carico.toml, or a package\n");
	printf("  fetch                  alias of install\n");
	printf("  remove <name>          remove a dependency from carico.toml\n");
	printf("  rm                     alias of remove\n");
	printf("  build [mioc args]      install deps and build via mioc\n");
	printf("  run [mioc args]        install deps, build and run via mioc\n");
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
			string name,version;
			parse_name_version(argv[2],name,version);
			InstallOptions opt;
			string err;
			if(!add_package(name,version,opt,err)){printf("error: %s\n",err.c_str());rc=1;}
		}
	}else if(cmd=="install"||cmd=="fetch"){
		InstallOptions opt;
		string name,version;
		bool has_name=false,arg_err=false;
		for(int i=2;i<argc;i++){
			string a=argv[i];
			if(a=="--enableall")opt.enable_all=true;
			else if(a=="--enable"){if(i+1<argc)opt.enable.push_back(argv[++i]);else arg_err=true;}
			else if(!a.empty()&&a[0]=='-'){printf("error: unknown option '%s'\n",a.c_str());arg_err=true;}
			else if(!has_name){has_name=true;parse_name_version(a,name,version);}
			else arg_err=true;
		}
		if(arg_err){printf("error: invalid arguments\n");rc=1;}
		else{
			string err;
			if(has_name){
				if(!add_package(name,version,opt,err)){printf("error: %s\n",err.c_str());rc=1;}
			}else{
				if(!install_all(opt,err)){printf("error: %s\n",err.c_str());rc=1;}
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
		for(int i=2;i<argc;i++)mioc_args.push_back(argv[i]);
		if(mioc_args.empty()){printf("error: '%s' requires input files\n",cmd.c_str());rc=1;}
		else{
			InstallOptions opt;
			string err;
			if(!install_all(opt,err)){printf("error: %s\n",err.c_str());rc=1;}
			else{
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