#include "inventory.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <istream>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
bool parce_till_char(std::istream& stream,int exp){
    while(1){
        int current=stream.get();
        if(current==exp){return true;}
        if(current==EOF){
            return 0;
        }
        if(std::isspace(current) || current=='\n' || current=='\r'){
            continue;
        }
        return 0;
    }
}
bool parce_int_spaces(std::istream& stream,int max_number,int &output){
    int64_t val=0;
    int state=0;
    while(1){
        int current=stream.get();
        char c=current;
        switch (state) {
            case(0):
                if(current==EOF){
                    return 0;
                }
                if(std::isspace(c)){
                    continue;
                }
                state=1;
                [[fallthrough]];
            case(1):
                if(c<'0' || c>'9'){
                    if(val>=1){
                        stream.unget();
                        output=val;
                        return 1;
                    }
                    else return 0;
                }
                if(c=='0' && val==0){
                    return 0;
                }
                val=val*10+c-'0';
                if(val>max_number){return 0;}
                break;
        }
    }
}

bool parce_int(std::istream& stream,int max_number,int &output){
    int64_t val=0;
    while(1){
        int current=stream.get();
        char c=current;
        if(c<'0' || c>'9'){
            if(val>=1){
                stream.unget();
                output=val;
                return 1;
            }
            else return 0;
        }
        if(c=='0' && val==0){
            return 0;
        }
        val=val*10+c-'0';
        if(val>max_number){return 0;}
    }
}
class ReportWriter: public inventory::ReportPublisher{
    void publish(const std::filesystem::path &destination, std::string_view json) override{
        std::filesystem::path tmp=destination;
        while(1){
            std::string filename=".tmp_"+std::to_string(rand())+".json";
            tmp.replace_filename(filename);
            if(!std::filesystem::exists(tmp)){break;}
        }
        std::ofstream dst(tmp);
        if(!dst.is_open()){
            throw std::runtime_error("failed to publish report '"+destination.string()+"'\n");
        }
        dst<<json;
        dst.close();
        if(dst.fail()){
            std::filesystem::remove(tmp);
            throw std::runtime_error("failed to publish report '"+destination.string()+"'\n");
        }
        try{
            std::filesystem::rename(tmp, destination);
        }catch(std::runtime_error &e){
            std::filesystem::remove(tmp);
            throw std::runtime_error("can't move tmp file into destination '"+destination.string()+"'\n");
        }
    }
};
bool is_valid_name(const std::string_view &s){
    if(s.size()<1 || s.size()>32){return 0;}
    for(char c:s){
        if((c<'A' || c>'Z') && (c<'0' || c>'9') && c!='_')return 0;
    }
    return 1;
}
} //namespace <anonim>

namespace inventory {

Config read_config(std::istream& stream) {
    if(!parce_till_char(stream, '{')){
        throw std::runtime_error("config is wrong format. no '{' at the begining\n");
    }
    if(!parce_till_char(stream, '"')){
        throw std::runtime_error("config is wrong format. no '\"' at after '{'\n");
    }
    std::string fieldname;
    std::getline(stream,fieldname,'"');
    if(fieldname!="max_stock"){
        throw std::runtime_error("fieldname should be max_stock\n");
    }
    if(!parce_till_char(stream,':')){
        throw std::runtime_error("config is wrong format. no ':' at after a field\n");
    }
    int val;
    if(!parce_int_spaces(stream, 1'000'000'000, val)){
        throw std::runtime_error("config is wrong format. int parcing error\n");
    }
    if(!parce_till_char(stream,'}')){
        throw std::runtime_error("config is wrong format. no '}' after the end of the JSON, or there is second field.\n");
    }
    if(!parce_till_char(stream,EOF)){
        throw std::runtime_error("config is wrong format. file didn't end after closing bracket\n");
    }
    return Config{val};
}


Report replay(std::istream& csv, const Config& config){
    Report report;
    std::string header;
    std::getline(csv,header);
    if(!header.empty()&& *header.rbegin()=='\r'){header.erase(header.size()-1,1);}
    if(header!="event_id,op,sku,from,to,qty"){
        throw std::runtime_error("header in csv is wrong at line:1\n");
    }
    std::string line;
    int linenumber=1;
    std::unordered_map<std::string,std::string> seen_ids;
    while(std::getline(csv, line)){
        linenumber++;
        if(!line.empty() && *line.rbegin()=='\r'){line.erase(line.size()-1,1);}
        if(line.empty()){
            throw std::runtime_error("line can't be empty. in a row:"+std::to_string(linenumber)+ "\n");
        }
        std::istringstream stream(line);
        std::string event_id,op,sku,from,to;
        int qty;
        std::getline(stream,event_id,',');
        std::getline(stream,op,',');
        std::getline(stream,sku,',');
        std::getline(stream,from,',');
        std::getline(stream,to,',');
        if(!parce_int(stream,1'000'000'000,qty)){
            throw std::runtime_error("qty is invalid. in a row:"+std::to_string(linenumber)+ "\n");
        }
        if(stream.get()!=EOF){
            throw std::runtime_error("scv has too many items. in a row:"+std::to_string(linenumber)+ "\n");
        }
        if(qty<1 || qty>1'000'000'000){
            throw std::runtime_error("qty is invalid. in a row:"+std::to_string(linenumber)+ "\n");
        }
        if(!is_valid_name(sku)){
            throw std::runtime_error("invalid sku. in a row:"+std::to_string(linenumber)+ "\n");
        }
        if(!is_valid_name(event_id)){
            throw std::runtime_error("invalid event_id. in a row:"+std::to_string(linenumber)+ "\n");
        }
        if(seen_ids.count(event_id)>0){
            if(seen_ids[event_id]!=line){
                throw std::runtime_error("ID="+event_id+" duplicate is diferent. in a row:"+std::to_string(linenumber)+ "\n");
            }
            report.duplicates++;
            continue;
        }
        seen_ids[event_id]=line;
        report.applied++;
        if(op=="RECEIVE"){
            report.total_units+=qty;
            if(!from.empty()){
                throw std::runtime_error("ID="+event_id+" on RECEIVE 'from' shuold be empty. in a row:"+std::to_string(linenumber)+ "\n");
            }
            if(!is_valid_name(to)){
                throw std::runtime_error("ID="+event_id+" invalid 'to'. in a row:"+std::to_string(linenumber)+ "\n");
            }
            bool mvt=0;
            for(auto &stock:report.stock){
                if(stock.warehouse==to && stock.sku==sku){
                    stock.qty+=qty;
                    if(stock.qty>config.max_stock){
                        throw std::runtime_error("ID="+event_id+" warehouse has too much stock. in a row:"+std::to_string(linenumber)+ "\n");
                    }
                    mvt=1;
                    break;
                }
            }
            if(!mvt){
                if(qty>config.max_stock){
                    throw std::runtime_error("ID="+event_id+" warehouse has too much stock. in a row:"+std::to_string(linenumber)+ "\n");
                }
                report.stock.push_back({to,sku,qty});
            }
        }
        else if(op=="MOVE"){
            if(!is_valid_name(to)){
                throw std::runtime_error("ID="+event_id+" invalid 'to'. in a row:"+std::to_string(linenumber)+ "\n");
            }
            if(!is_valid_name(from)){
                throw std::runtime_error("ID="+event_id+" invalid 'from'. in a row:"+std::to_string(linenumber)+ "\n");
            }
            bool mvt=0;
            bool mvf=0;
            StockEntry *toStock=0;
            StockEntry *fromStock=0;
            if(to==from){
                throw std::runtime_error("ID="+event_id+" on MOVE: 'to' and 'from' should differ. in a row:"+std::to_string(linenumber)+ "\n");
            }
            for(auto &stock:report.stock){
                if(stock.warehouse==to && stock.sku==sku && !mvt){
                    if(stock.qty+qty>config.max_stock){
                        throw std::runtime_error("ID="+event_id+" warehouse has too much stock. in a row:"+std::to_string(linenumber)+ "\n");
                    }
                    mvt=1;
                    toStock=&stock;
                }
                if(stock.warehouse==from && stock.sku==sku && !mvf){
                    if(stock.qty<qty){
                        throw std::runtime_error("ID="+event_id+" on MOVE: warehouse had too litle stock. in a row:"+std::to_string(linenumber)+ "\n");
                    }
                    fromStock=&stock;
                    mvf=1;
                }
            }
            if(!mvf){
                throw std::runtime_error("ID="+event_id+" on MOVE: warehouse had too litle stock. in a row:"+std::to_string(linenumber)+ "\n");
            }else{
                fromStock->qty-=qty;
            }
            if(!mvt){
                if(qty>config.max_stock){
                    throw std::runtime_error("ID="+event_id+" warehouse has too much stock. in a row:"+std::to_string(linenumber)+ "\n");
                }
                report.stock.push_back({to,sku,qty});
            }else{
                toStock->qty+=qty;
            }

        }
        else if(op=="ISSUE"){
            report.total_units-=qty;
            if(!is_valid_name(from)){
                throw std::runtime_error("ID="+event_id+" invalid 'from'. in a row:"+std::to_string(linenumber)+ "\n");
            }
            if(!to.empty()){
                throw std::runtime_error("ID="+event_id+" on ISSUE 'to' shuold be empty. in a row:"+std::to_string(linenumber)+ "\n");
            }
            bool mvf=0;
            for(auto &stock:report.stock){
                if(stock.warehouse==from && stock.sku==sku){
                    if(stock.qty<qty){
                        throw std::runtime_error("ID="+event_id+" on ISSUE: warehouse had too litle stock. in a row:"+std::to_string(linenumber)+ "\n");
                    }
                    stock.qty-=qty;
                    mvf=1;
                    break;
                }
            }
            if(!mvf){
                throw std::runtime_error("ID="+event_id+" on ISSUE: warehouse had too litle stock. in a row:"+std::to_string(linenumber)+ "\n");
            }
        }else {
            throw std::runtime_error("ID="+event_id+" unknown operation. in a row:"+std::to_string(linenumber)+ "\n");
        }
    }
    for(auto it=report.stock.begin();it!=report.stock.end();){
        if(it->qty==0){
            it=report.stock.erase(it);
        }else{it++;}
    }
    std::sort(report.stock.begin(),report.stock.end(),[](const StockEntry &a,const StockEntry &b){
                if(a.warehouse!=b.warehouse)return a.warehouse<b.warehouse;
                if(a.sku!=b.sku)return a.sku<b.sku;
                return false;
            });
    return report;
}

std::string render_json(const Report& report) {
    std::ostringstream s;
    s<<"{\n\t\"applied\": "<<report.applied<<",\n";
    s<<"\t\"duplicates\": "<<report.duplicates<<",\n";
    s<<"\t\"total_units\": "<<report.total_units<<",\n";
    s<<"\t\"stock\": [\n";
    int i=0;
    for(auto &stock:report.stock){
        if(stock.qty>0){
            if(i!=0){s<<",\n";}
            s<<"\t\t{\"warehouse\": \""<<stock.warehouse<<"\", \"sku\": \""<<stock.sku<<"\", \"qty\": "<<stock.qty<<"}";
            i++;
        }
    }
    s<<"\n\t]\n}";
    return s.str();
}

int run_with_publisher(const std::filesystem::path& config_path,
                       const std::filesystem::path& events_path,
                       const std::filesystem::path& report_path,
                       ReportPublisher& publisher,
                       std::ostream& errors){
    Config cfg;
    try {
        std::ifstream config(config_path);
        if(!config.is_open()){
            errors<<"can't open file: '"+config_path.string()+"'\n";
            return 1;}
        cfg=read_config(config);
    } catch (std::runtime_error &e) {
        errors<<e.what();
        errors<<"error in json file: "<<config_path<<"\n";
        return 1;
    }
    Report report;
    try {
        std::ifstream events(events_path);
        if(!events.is_open()){
            errors<<"can't open file: '"+events_path.string()+"'\n";
            return 1;
        }
        report=replay(events, cfg);
    } catch (std::runtime_error &e) {
        errors<<e.what();
        errors<<"error in scv file: "<<events_path<<"\n";
        return 1;
    }
    std::string json=render_json(report);
    try{
        publisher.publish(report_path, json);
    }
    catch(std::runtime_error &e){
        errors<<e.what();
        return 1;
    }
    return 0;
}

int run(const std::filesystem::path& config_path,
        const std::filesystem::path& events_path,
        const std::filesystem::path& report_path,
        std::ostream& errors){
    ReportWriter publisher;
    return run_with_publisher(config_path,events_path,report_path,publisher,errors);
}

}  // namespace inventory
