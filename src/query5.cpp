#include "query5.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <thread>
#include <mutex>
#include <vector>
#include <string>
#include <unordered_map>
#include <map>
#include <algorithm>
#include<functional>
#include<iomanip>


struct Customer { int custkey, nationkey; };
struct Orders { int orderkey, custkey; std::string orderdate; };
struct LineItem { int orderkey, suppkey; double price, discount; };
struct Supplier { int suppkey, nationkey; };
struct Nation { int nationkey, regionkey; std::string name; };
struct Region { int regionkey; std::string name; };

std::mutex result_mutex;
// Function to parse command line arguments
bool parseArgs(int argc, char* argv[], std::string& r_name, std::string& start_date, std::string& end_date, int& num_threads, std::string& table_path, std::string& result_path) {
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--r_name") r_name = argv[++i];
        else if (arg == "--start_date") start_date = argv[++i];
        else if (arg == "--end_date") end_date = argv[++i];
        else if (arg == "--threads") num_threads = std::stoi(argv[++i]);
        else if (arg == "--table_path") table_path = argv[++i];
        else if (arg == "--result_path") result_path = argv[++i];
    }
    return true;
}

template<typename T>
bool readTable(const std::string& file,
               std::vector<T>& data,
               std::function<T(std::string&)> parser) {

    std::ifstream in(file);
    if (!in) return false;

    std::string line;
    while (std::getline(in, line)) {
        data.push_back(parser(line));
    }
    return true;
}


// Function to read TPCH data from the specified paths
bool readTPCHData(const std::string& path,
                  std::vector<Customer>& customers,
                  std::vector<Orders>& orders,
                  std::vector<LineItem>& lineitems,
                  std::vector<Supplier>& suppliers,
                  std::vector<Nation>& nations,
                  std::vector<Region>& regions) {
    return
    readTable<Customer>(path + "/customer.tbl", customers, [](std::string& l){
        std::stringstream ss(l);
        Customer c;
        std::string tmp;

        std::getline(ss, tmp, '|'); c.custkey = std::stoi(tmp);
        std::getline(ss, tmp, '|'); // skip name
        std::getline(ss, tmp, '|'); // skip address
        std::getline(ss, tmp, '|'); c.nationkey = std::stoi(tmp);
        return c;
    }) &&

    readTable<Orders>(path + "/orders.tbl", orders, [](std::string& l){
        std::stringstream ss(l);
        Orders o;
        std::string tmp;

        std::getline(ss, tmp, '|'); o.orderkey = std::stoi(tmp);
        std::getline(ss, tmp, '|'); o.custkey = std::stoi(tmp);
        std::getline(ss, tmp, '|');
        std::getline(ss, o.orderdate, '|');
        return o;
    }) &&

    readTable<LineItem>(path + "/lineitem.tbl", lineitems, [](std::string& l){
        std::stringstream ss(l);
        LineItem li;
        std::string tmp;

        std::getline(ss, tmp, '|'); li.orderkey = std::stoi(tmp);
        std::getline(ss, tmp, '|'); // partkey
        std::getline(ss, tmp, '|'); li.suppkey = std::stoi(tmp);
        std::getline(ss, tmp, '|'); // linenumber
        std::getline(ss, tmp, '|'); // quantity
        std::getline(ss, tmp, '|'); li.price = std::stod(tmp);
        std::getline(ss, tmp, '|'); li.discount = std::stod(tmp);
        return li;
    }) &&

    readTable<Supplier>(path + "/supplier.tbl", suppliers, [](std::string& l){
        std::stringstream ss(l);
        Supplier s;
        std::string tmp;

        std::getline(ss, tmp, '|'); s.suppkey = std::stoi(tmp);
        std::getline(ss, tmp, '|');
        std::getline(ss, tmp, '|');
        std::getline(ss, tmp, '|'); s.nationkey = std::stoi(tmp);
        return s;
    }) &&

    readTable<Nation>(path + "/nation.tbl", nations, [](std::string& l){
        std::stringstream ss(l);
        Nation n;
        std::string tmp;

        std::getline(ss, tmp, '|'); n.nationkey = std::stoi(tmp);
        std::getline(ss, n.name, '|');
        std::getline(ss, tmp, '|'); n.regionkey = std::stoi(tmp);
        return n;
    }) &&

    readTable<Region>(path + "/region.tbl", regions, [](std::string& l){
        std::stringstream ss(l);
        Region r;
        std::string tmp;

        std::getline(ss, tmp, '|'); r.regionkey = std::stoi(tmp);
        std::getline(ss, r.name, '|');
        return r;
    });
}



bool executeQuery5(
    const std::string& r_name, const std::string& start_date, const std::string& end_date,
    int num_threads,
    const std::vector<Customer>& customers,
    const std::vector<Orders>& orders,
    const std::vector<LineItem>& lineitems,
    const std::vector<Supplier>& suppliers,
    const std::vector<Nation>& nations,
    const std::vector<Region>& regions,
    std::map<std::string,double>& results) {
     std::unordered_map<int,int> custNation;
    std::unordered_map<int,int> suppNation;
    std::unordered_map<int,std::string> nationName;
    std::unordered_map<int,int> nationRegion;
    std::unordered_map<int,Orders> orderMap;

    for (const auto& c : customers) custNation[c.custkey] = c.nationkey;
    for (const auto& s : suppliers) suppNation[s.suppkey] = s.nationkey;
    for (const auto& n : nations) {
        nationName[n.nationkey] = n.name;
        nationRegion[n.nationkey] = n.regionkey;
    }
    for (const auto& o : orders) {
        if (o.orderdate >= start_date && o.orderdate < end_date)
            orderMap[o.orderkey] = o;
    }

    int asia_region = -1;
    for (const auto& r : regions)
        if (r.name == r_name) asia_region = r.regionkey;

    auto worker = [&](int tid){
        std::map<std::string,double> local;
        for (size_t i = tid; i < lineitems.size(); i += num_threads) {
            const auto& li = lineitems[i];
            auto itOrder = orderMap.find(li.orderkey);
            if (itOrder == orderMap.end()) continue;

            const Orders& o = itOrder->second;
            int custNat = custNation[o.custkey];
            int suppNat = suppNation[li.suppkey];

            if (custNat != suppNat) continue;
            if (nationRegion[suppNat] != asia_region) continue;

            local[nationName[suppNat]] += li.price * (1.0 - li.discount);
        }

        std::lock_guard<std::mutex> g(result_mutex);
        for (const auto& p : local)
            results[p.first] += p.second;
    };

    std::vector<std::thread> threads;
    for (int i = 0; i < num_threads; i++)
        threads.emplace_back(worker, i);
    for (auto& t : threads)
        t.join();

    return true;
}


bool outputResults(const std::string& result_path, const std::map<std::string, double>& results) {
     std::unordered_map<int,int> custNation;
    std::unordered_map<int,int> suppNation;
    std::unordered_map<int,std::string> nationName;
    std::unordered_map<int,int> nationRegion;
    std::unordered_map<int,Orders> orderMap;

    for (const auto& c : customers) custNation[c.custkey] = c.nationkey;
    for (const auto& s : suppliers) suppNation[s.suppkey] = s.nationkey;
    for (const auto& n : nations) {
        nationName[n.nationkey] = n.name;
        nationRegion[n.nationkey] = n.regionkey;
    }
    for (const auto& o : orders) {
        if (o.orderdate >= start_date && o.orderdate < end_date)
            orderMap[o.orderkey] = o;
    }

    int asia_region = -1;
    for (const auto& r : regions)
        if (r.name == r_name) asia_region = r.regionkey;

    auto worker = [&](int tid){
        std::map<std::string,double> local;
        for (size_t i = tid; i < lineitems.size(); i += num_threads) {
            const auto& li = lineitems[i];
            auto itOrder = orderMap.find(li.orderkey);
            if (itOrder == orderMap.end()) continue;

            const Orders& o = itOrder->second;
            int custNat = custNation[o.custkey];
            int suppNat = suppNation[li.suppkey];

            if (custNat != suppNat) continue;
            if (nationRegion[suppNat] != asia_region) continue;

            local[nationName[suppNat]] += li.price * (1.0 - li.discount);
        }

        std::lock_guard<std::mutex> g(result_mutex);
        for (const auto& p : local)
            results[p.first] += p.second;
    };

    std::vector<std::thread> threads;
    for (int i = 0; i < num_threads; i++)
        threads.emplace_back(worker, i);
    for (auto& t : threads)
        t.join();

    return true;
}
