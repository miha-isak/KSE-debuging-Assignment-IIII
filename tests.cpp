#include "inventory.hpp"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

const std::filesystem::path TMP=".tmp.report.json";
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
class TestReportPublisher: public inventory::ReportPublisher{
    public:
        std::filesystem::path destination;
        std::string json;
        int number_of_tries_to_publish;
        bool shoulderror;
        TestReportPublisher():destination(""),json(""),number_of_tries_to_publish(0),shoulderror(0){}
    void publish(const std::filesystem::path &destination, std::string_view json) override{
        
        number_of_tries_to_publish++;
        this->json=json;
        this->destination=destination;
        if(shoulderror){
            throw std::runtime_error("failed to publish report\n");
        }
    }
};
bool json_is_eq(const std::string_view &a,const std::string_view &b){
    size_t i=0;
    size_t j=0;
    while(1){
        while(i<a.size() && std::isspace(a[i])){
            i++;
        }
        while(j<b.size() &&std::isspace(b[j])){
            j++;
        }
        if(i>=a.size())break;;
        if(j>=b.size())break;;
        if(a[i]!=b[j]){
            std::cout<<"error "<<a[i]<<' '<<b[j]<<"\n";
            return 0;
        }
        i++;
        j++;
    }
    
    if(i>=a.size() && j>=b.size())return 1;
    return 0;
}
void accepts_config_with_whitespace() {
    std::istringstream input("{\n  \"max_stock\" : 5\n}\n");
    require(inventory::read_config(input).max_stock == 5, "max_stock should be 5");
}

void repeats_do_not_apply_twice() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,4\r\n"
        "E2,ISSUE,SCOPE,LAB_A,,3\r\n"
        "E2,ISSUE,SCOPE,LAB_A,,3");
    const auto report = inventory::replay(journal, {5});
    require(report.applied == 2, "expected two applied events");
    require(report.duplicates == 1, "expected one duplicate");
    require(report.total_units == 1, "expected one unit across all warehouses");
    require(report.stock.size() == 1, "expected one stock entry");
    const auto& entry = report.stock.front();
    require(entry.warehouse == "LAB_A" && entry.sku == "SCOPE" && entry.qty == 1,
            "expected one SCOPE at LAB_A");
}
void test_successful_report(){
    TestReportPublisher rp;
    std::ostringstream errors;
    const int exitcode = inventory::run_with_publisher("examples/config.json","examples/events.csv" ,TMP,rp,errors);
    require(errors.str().empty(), "no error messages");
    require(exitcode==0, "expected exitcode 0");
    require(rp.number_of_tries_to_publish==1, "should be published");
    require(rp.destination==TMP, "should be published with correct destination");
    std::ifstream correct("examples/expected.json");
    std::ostringstream correct_str;
    correct_str<<correct.rdbuf();
    require(json_is_eq(rp.json,correct_str.str()), "json is expected");
}
void test_absent_input_file(){
    TestReportPublisher rp;
    std::ostringstream errors;
    const int exitcode = inventory::run_with_publisher("examples/defenelty_doesn't_exist.json","examples/events.csv" ,TMP,rp,errors);
    require(errors.str()=="can't open file: 'examples/defenelty_doesn't_exist.json'\n", "file doesn't exist error is present");
    require(exitcode==1, "expected exitcode 1");
    require(rp.number_of_tries_to_publish==0, "should not be published");
}
void test_no_modifications(){
    std::ostringstream errors;
    {
        std::ofstream dst(TMP,std::ios_base::binary);
        for(int i=0;i<255;i++){dst<<char(i);}
    }
    const int exitcode = inventory::run("examples/config.json","examples/conflict.csv" ,TMP,errors);
    require(exitcode==1, "expected exitcode 1");
    {
        std::ifstream dst(TMP,std::ios_base::binary);
        for(int i=0;i<255;i++){
            char v=dst.get();
            require(v==(char)i, "report.json didn't change at char: "+std::to_string(i));
        }
    }
}
void test_failed_to_publish(){
    TestReportPublisher rp;
    rp.shoulderror=1;
    std::ostringstream errors;
    const int exitcode = inventory::run_with_publisher("examples/config.json","examples/events.csv" ,TMP,rp,errors);
    require(errors.str()=="failed to publish report\n", "correct error on publish report failed");
    require(exitcode==1, "expected exitcode 1");
    require(rp.number_of_tries_to_publish==1, "should be tried to published");
}
void test_at_the_limit(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,5\r\n"
        "E2,MOVE,SCOPE,LAB_A,LAB_B,5\r\n"
        "E3,ISSUE,SCOPE,LAB_B,,5");
    const auto report = inventory::replay(journal, {5});
    require(report.applied == 3, "expected three applied events");
    require(report.duplicates == 0, "expected zero duplicate");
    require(report.total_units == 0, "expected zero unit across all warehouses");
}
void test_over_the_limit_receive(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,6\r\n"
        "E2,MOVE,SCOPE,LAB_A,LAB_B,5\r\n"
        "E3,ISSUE,SCOPE,LAB_B,,5");
    std::string error;
    inventory::Report report;
    try{
        report = inventory::replay(journal, {5});
    }catch(std::runtime_error &e){error=e.what();}
    require(error=="ID=E1 warehouse has too much stock. in a row:2\n", "too much on RECEIVE");
}
void test_over_the_limit_move(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,5\r\n"
        "E2,RECEIVE,SCOPE,,LAB_B,1\r\n"
        "E3,MOVE,SCOPE,LAB_A,LAB_B,5\r\n"
        "E4,ISSUE,SCOPE,LAB_B,,5");
    std::string error;
    inventory::Report report;
    try{
        report = inventory::replay(journal, {5});
    }catch(std::runtime_error &e){error=e.what();}
    require(error=="ID=E3 warehouse has too much stock. in a row:4\n", "too much on MOVE");
}

void test_issue_more_than_in_warehouse(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,3\r\n"
        "E2,ISSUE,SCOPE,LAB_A,,4");
    std::string error;
    inventory::Report report;
    try{
        report = inventory::replay(journal, {5});
    }catch(std::runtime_error &e){error=e.what();}
    require(error=="ID=E2 on ISSUE: warehouse had too litle stock. in a row:3\n", "too little on issue");
}
void test_move_more_than_in_warehouse(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,3\r\n"
        "E2,MOVE,SCOPE,LAB_A,LAB_B,4");
    std::string error;
    inventory::Report report;
    try{
        report = inventory::replay(journal, {5});
    }catch(std::runtime_error &e){error=e.what();}
    require(error=="ID=E2 on MOVE: warehouse had too litle stock. in a row:3\n", "too little on move");
}
void test_id_conflict(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,3\r\n"
        "E1,ISSUE,SCOPE,LAB_A,,3");
    std::string error;
    inventory::Report report;
    try{
        report = inventory::replay(journal, {5});
    }catch(std::runtime_error &e){error=e.what();}
    require(error=="ID=E1 duplicate is diferent. in a row:3\n", "id confict");
}
void test_large_amaunt(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPEA,,LAB_A,1000000000\r\n"
        "E2,RECEIVE,SCOPEB,,LAB_A,1000000000\r\n"
        "E3,RECEIVE,SCOPEC,,LAB_A,1000000000");
    inventory::Report report;
    report = inventory::replay(journal, {1000'000'000LL});
    require(report.total_units==3000'000'000, "holding more that in int32");
    require(report.stock.size()==3, "3 stocks");
}
void test_several_sku(){
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPEB,,LAB_A,1\r\n"
        "E2,RECEIVE,SCOPEA,,LAB_A,1\r\n"
        "E3,RECEIVE,SCOPEC,,LAB_A,1");
    const auto report = inventory::replay(journal, {5});
    require(report.applied == 3, "expected three applied events");
    require(report.duplicates == 0, "expected zero duplicate");
    require(report.total_units == 3, "expected three unit across all warehouses");
    require(report.stock.size() == 3, "expected three stock entry");
    const auto& entry0 = report.stock[0];
    const auto& entry1 = report.stock[1];
    const auto& entry2 = report.stock[2];
    require(entry0.warehouse=="LAB_A" && entry0.sku=="SCOPEA" && entry0.qty == 1,"expected one SCOPEA at LAB_A");
    require(entry1.warehouse=="LAB_A" && entry1.sku=="SCOPEB" && entry1.qty == 1,"expected one SCOPEB at LAB_A");
    require(entry2.warehouse=="LAB_A" && entry2.sku=="SCOPEC" && entry2.qty == 1,"expected one SCOPEC at LAB_A");
}
void test_replace_old_report(){
    std::ostringstream errors;
    {
        std::ofstream dst(TMP);
        dst<<"hello";
    }
    const int exitcode = inventory::run("examples/config.json","examples/events.csv" ,TMP,errors);
    require(errors.str().empty(), "no error on relace old report");
    require(exitcode==0, "expected exitcode 0");
    {
        std::ifstream dst(TMP);
        std::ifstream correct("examples/expected.json");
        std::ostringstream correct_str;
        std::ostringstream dst_str;
        correct_str<<correct.rdbuf();
        dst_str<<dst.rdbuf();
        require(json_is_eq(correct_str.str(),dst_str.str()),"json is correct, report was overwriten");
    }
}
void test_no_modifications_without_infile(){
    std::ostringstream errors;
    {
        std::ofstream dst(TMP,std::ios_base::binary);
        for(int i=0;i<255;i++){dst<<char(i);}
    }
    const int exitcode = inventory::run("examples/defenelty_doesn't_exist.json","examples/conflict.csv" ,TMP,errors);
    require(exitcode==1, "expected exitcode 1");
    {
        std::ifstream dst(TMP,std::ios_base::binary);
        for(int i=0;i<255;i++){
            char v=dst.get();
            require(v==(char)i, "report.json didn't change at char: "+std::to_string(i));
        }
    }
}
}  // namespace

int main() {
    const struct Test {
        const char* name;
        void (*run)();
    } tests[] = {
        {"configuration accepts whitespace", accepts_config_with_whitespace},
        {"repeated events applied once", repeats_do_not_apply_twice},
        {"successful report writen", test_successful_report},
        {"absent input file", test_absent_input_file},
        {"test no modifications", test_no_modifications},
        {"failed to publish", test_failed_to_publish},
        {"test at the limit", test_at_the_limit},
        {"test over the limit receive", test_over_the_limit_receive},
        {"test over the limit move", test_over_the_limit_move},
        {"test issue more than in a warehouse", test_issue_more_than_in_warehouse},
        {"test move more than in a warehouse ", test_move_more_than_in_warehouse},
        {"test id confict", test_id_conflict},
        {"test large amount", test_large_amaunt},
        {"test several sku", test_several_sku},
        {"test replace old report", test_replace_old_report},
        {"test no modifications without input file", test_no_modifications_without_infile},
    };
    int failed = 0;

    for (const auto& test : tests) {
        try {
            test.run();
        } catch (const std::exception& error) {
            ++failed;
            std::cerr << "FAIL " << test.name << ": " << error.what() << '\n';
        }
    }
    if(failed==0){
        std::cout << "All test passed\n"; 
    }
    return failed == 0 ? 0 : 1;
}
