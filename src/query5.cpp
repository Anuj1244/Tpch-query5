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
#include <iomanip>

using namespace std;

/* ============================================================
   STRUCT DEFINITIONS
   Each struct represents one TPCH table row
   ============================================================ */

// CUSTOMER table (only required columns)
struct Customer {
    int custkey;
    int nationkey;
};

// ORDERS table
struct Orders {
    int orderkey;
    int custkey;
    string orderdate;
};

// LINEITEM table
struct LineItem {
    int orderkey;
    int suppkey;
    double price;
    double discount;
};

// SUPPLIER table
struct Supplier {
    int suppkey;
    int nationkey;
};

// NATION table
struct Nation {
    int nationkey;
    int regionkey;
    string name;
};

// REGION table
struct Region {
    int regionkey;
    string name;
};

/* ============================================================
   GLOBAL MUTEX
   Used to protect shared result map when using threads
   ============================================================ */
mutex result_mutex;

/* ============================================================
   COMMAND LINE ARGUMENT PARSER
   Reads arguments passed from terminal
   ============================================================ */
bool parseArgs(int argc, char* argv[],
               string& r_name,
               string& start_date,
               string& end_date,
               int& num_threads,
               string& table_path,
               string& result_path) {

    for (int i = 1; i < argc; i++) {
        string arg = argv[i];

        if (arg == "--r_name") r_name = argv[++i];
        else if (arg == "--start_date") start_date = argv[++i];
        else if (arg == "--end_date") end_date = argv[++i];
        else if (arg == "--threads") num_threads = stoi(argv[++i]);
        else if (arg == "--table_path") table_path = argv[++i];
        else if (arg == "--result_path") result_path = argv[++i];
    }
    return true;
}

/* ============================================================
   FILE READING FUNCTIONS
   Each function reads one .tbl file line by line
   ============================================================ */

bool readCustomer(const string& file, vector<Customer>& customers) {
    ifstream in(file);
    if (!in) return false;

    string line, temp;
    while (getline(in, line)) {
        stringstream ss(line);
        Customer c;

        getline(ss, temp, '|'); c.custkey = stoi(temp);
        getline(ss, temp, '|'); // skip name
        getline(ss, temp, '|'); // skip address
        getline(ss, temp, '|'); c.nationkey = stoi(temp);

        customers.push_back(c);
    }
    return true;
}

bool readOrders(const string& file, vector<Orders>& orders) {
    ifstream in(file);
    if (!in) return false;

    string line, temp;
    while (getline(in, line)) {
        stringstream ss(line);
        Orders o;

        getline(ss, temp, '|'); o.orderkey = stoi(temp);
        getline(ss, temp, '|'); o.custkey = stoi(temp);
        getline(ss, temp, '|'); // skip status
        getline(ss, o.orderdate, '|');

        orders.push_back(o);
    }
    return true;
}

bool readLineItem(const string& file, vector<LineItem>& lineitems) {
    ifstream in(file);
    if (!in) return false;

    string line, temp;
    while (getline(in, line)) {
        stringstream ss(line);
        LineItem li;

        getline(ss, temp, '|'); li.orderkey = stoi(temp);
        getline(ss, temp, '|'); // skip partkey
        getline(ss, temp, '|'); li.suppkey = stoi(temp);
        getline(ss, temp, '|'); // skip linenumber
        getline(ss, temp, '|'); // skip quantity
        getline(ss, temp, '|'); li.price = stod(temp);
        getline(ss, temp, '|'); li.discount = stod(temp);

        lineitems.push_back(li);
    }
    return true;
}

bool readSupplier(const string& file, vector<Supplier>& suppliers) {
    ifstream in(file);
    if (!in) return false;

    string line, temp;
    while (getline(in, line)) {
        stringstream ss(line);
        Supplier s;

        getline(ss, temp, '|'); s.suppkey = stoi(temp);
        getline(ss, temp, '|'); // skip name
        getline(ss, temp, '|'); // skip address
        getline(ss, temp, '|'); s.nationkey = stoi(temp);

        suppliers.push_back(s);
    }
    return true;
}

bool readNation(const string& file, vector<Nation>& nations) {
    ifstream in(file);
    if (!in) return false;

    string line, temp;
    while (getline(in, line)) {
        stringstream ss(line);
        Nation n;

        getline(ss, temp, '|'); n.nationkey = stoi(temp);
        getline(ss, n.name, '|');
        getline(ss, temp, '|'); n.regionkey = stoi(temp);

        nations.push_back(n);
    }
    return true;
}

bool readRegion(const string& file, vector<Region>& regions) {
    ifstream in(file);
    if (!in) return false;

    string line, temp;
    while (getline(in, line)) {
        stringstream ss(line);
        Region r;

        getline(ss, temp, '|'); r.regionkey = stoi(temp);
        getline(ss, r.name, '|');

        regions.push_back(r);
    }
    return true;
}

/* ============================================================
   READ ALL TPCH TABLES
   ============================================================ */
bool readTPCHData(const string& path,
                  vector<Customer>& customers,
                  vector<Orders>& orders,
                  vector<LineItem>& lineitems,
                  vector<Supplier>& suppliers,
                  vector<Nation>& nations,
                  vector<Region>& regions) {

    return readCustomer(path + "/customer.tbl", customers) &&
           readOrders(path + "/orders.tbl", orders) &&
           readLineItem(path + "/lineitem.tbl", lineitems) &&
           readSupplier(path + "/supplier.tbl", suppliers) &&
           readNation(path + "/nation.tbl", nations) &&
           readRegion(path + "/region.tbl", regions);
}

/* ============================================================
   WORKER THREAD FUNCTION
   Each thread processes part of lineitems table
   ============================================================ */
void workerFunction(int tid,
                    int num_threads,
                    int region_key,
                    const vector<LineItem>& lineitems,
                    const unordered_map<int, Orders>& orderMap,
                    const unordered_map<int, int>& custNation,
                    const unordered_map<int, int>& suppNation,
                    const unordered_map<int, int>& nationRegion,
                    const unordered_map<int, string>& nationName,
                    map<string, double>& results) {

    map<string, double> local_result;

    // Each thread jumps by num_threads (round-robin)
    for (size_t i = tid; i < lineitems.size(); i += num_threads) {

        const LineItem& li = lineitems[i];

        // Check order exists in date range
        auto it = orderMap.find(li.orderkey);
        if (it == orderMap.end()) continue;

        int custNat = custNation.at(it->second.custkey);
        int suppNat = suppNation.at(li.suppkey);

        // Customer and supplier must be from same nation
        if (custNat != suppNat) continue;

        // Nation must belong to selected region
        if (nationRegion.at(suppNat) != region_key) continue;

        // Revenue calculation
        local_result[nationName.at(suppNat)] +=
            li.price * (1.0 - li.discount);
    }

    // Merge local results into global results safely
    lock_guard<mutex> lock(result_mutex);
    for (auto& p : local_result)
        results[p.first] += p.second;
}

/* ============================================================
   EXECUTE TPC-H QUERY 5
   ============================================================ */
bool executeQuery5(const string& r_name,
                   const string& start_date,
                   const string& end_date,
                   int num_threads,
                   const vector<Customer>& customers,
                   const vector<Orders>& orders,
                   const vector<LineItem>& lineitems,
                   const vector<Supplier>& suppliers,
                   const vector<Nation>& nations,
                   const vector<Region>& regions,
                   map<string, double>& results) {

    unordered_map<int, int> custNation, suppNation, nationRegion;
    unordered_map<int, string> nationName;
    unordered_map<int, Orders> orderMap;

    // Build lookup maps for fast join
    for (auto& c : customers) custNation[c.custkey] = c.nationkey;
    for (auto& s : suppliers) suppNation[s.suppkey] = s.nationkey;
    for (auto& n : nations) {
        nationName[n.nationkey] = n.name;
        nationRegion[n.nationkey] = n.regionkey;
    }

    // Filter orders by date
    for (auto& o : orders)
        if (o.orderdate >= start_date && o.orderdate < end_date)
            orderMap[o.orderkey] = o;

    // Find region key
    int region_key = -1;
    for (auto& r : regions)
        if (r.name == r_name)
            region_key = r.regionkey;

    // Start threads
    vector<thread> threads;
    for (int i = 0; i < num_threads; i++)
        threads.emplace_back(workerFunction, i, num_threads,
                             region_key, cref(lineitems),
                             cref(orderMap), cref(custNation),
                             cref(suppNation), cref(nationRegion),
                             cref(nationName), ref(results));

    for (auto& t : threads) t.join();
    return true;
}

/* ============================================================
   WRITE OUTPUT TO FILE
   ============================================================ */
bool outputResults(const string& path, const map<string, double>& results) {
    ofstream out(path);
    for (auto& p : results)
        out << p.first << " | "
            << fixed << setprecision(2)
            << p.second << endl;
    return true;
}


