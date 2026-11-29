#ifndef CARICO_HTTP_HPP
#define CARICO_HTTP_HPP
#include"util.hpp"
#include<curl/curl.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include<windows.h>
#endif

namespace carico{
// 查找 CA 证书包：优先环境变量，其次程序同目录 cacert.pem，最后常见系统路径。
static string ca_bundle_path(){
	const char* env=getenv("CURL_CA_BUNDLE");
	if(env&&*env&&file_exists(env))return env;
	env=getenv("SSL_CERT_FILE");
	if(env&&*env&&file_exists(env))return env;
	vector<string> cands;
#ifdef _WIN32
	char buf[4096];
	DWORD n=GetModuleFileNameA(nullptr,buf,sizeof(buf));
	if(n>0&&n<sizeof(buf)){
		string exe(buf,n);
		size_t s=exe.find_last_of("/\\");
		if(s!=string::npos)cands.push_back(join_path(exe.substr(0,s),"cacert.pem"));
	}
	cands.push_back("C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt");
	cands.push_back("C:/msys64/usr/ssl/certs/ca-bundle.crt");
#else
	cands.push_back("/etc/ssl/certs/ca-certificates.crt");
#endif
	cands.push_back("cacert.pem");
	for(const auto& p:cands)if(file_exists(p))return p;
	return "";
}
static void curl_apply_cainfo(CURL* c){
	string ca=ca_bundle_path();
	if(!ca.empty())curl_easy_setopt(c,CURLOPT_CAINFO,ca.c_str());
}
static void curl_setup_common(CURL* c,long timeout_sec){
	curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,1L);
	curl_easy_setopt(c,CURLOPT_TIMEOUT,timeout_sec);
	curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
	curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
	curl_apply_cainfo(c);
}
struct HttpResponse{
	long code=0;
	string body;
	string err;
};
static size_t http_write_cb(char* ptr,size_t size,size_t nmemb,void* userdata){
	string* s=static_cast<string*>(userdata);
	s->append(ptr,size*nmemb);
	return size*nmemb;
}
static HttpResponse http_get(const string& url,long timeout_sec=30){
	HttpResponse r;
	CURL* c=curl_easy_init();
	if(!c){r.err="curl_easy_init failed";return r;}
	curl_easy_setopt(c,CURLOPT_URL,url.c_str());
	curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,http_write_cb);
	curl_easy_setopt(c,CURLOPT_WRITEDATA,&r.body);
	curl_setup_common(c,timeout_sec);
	CURLcode rc=curl_easy_perform(c);
	if(rc!=CURLE_OK){
		r.err=curl_easy_strerror(rc);
		curl_easy_cleanup(c);
		return r;
	}
	curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&r.code);
	curl_easy_cleanup(c);
	return r;
}
static bool http_download_to_file(const string& url,const string& out_path,string& err,long timeout_sec=120){
	CURL* c=curl_easy_init();
	if(!c){err="curl_easy_init failed";return false;}
	FILE* f=fopen(out_path.c_str(),"wb");
	if(!f){err="cannot open output file: "+out_path;curl_easy_cleanup(c);return false;}
	curl_easy_setopt(c,CURLOPT_URL,url.c_str());
	curl_easy_setopt(c,CURLOPT_WRITEDATA,f);
	curl_setup_common(c,timeout_sec);
	curl_easy_setopt(c,CURLOPT_FAILONERROR,1L);
	CURLcode rc=curl_easy_perform(c);
	fclose(f);
	curl_easy_cleanup(c);
	if(rc!=CURLE_OK){
		err=curl_easy_strerror(rc);
		std::remove(out_path.c_str());
		return false;
	}
	return true;
}
}

#endif