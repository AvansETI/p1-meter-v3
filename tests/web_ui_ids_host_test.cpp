// Host test: every id="..." in the web interface (WebUi.h) occurs once. A duplicate id made the "Remote log"
// setting read the log viewer's select instead (#91).
//   g++ -std=c++17 tests/web_ui_ids_host_test.cpp -o /tmp/web_ui_ids_test && /tmp/web_ui_ids_test firmware/sm-esp32c3/WebUi.h
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <sstream>
#include <string>

int main(int argc, char **argv)
{
  if( argc < 2 ) { std::cerr << "usage: web_ui_ids_test WebUi.h\n"; return 2; }
  std::ifstream in(argv[1]);
  std::stringstream ss;
  ss << in.rdbuf();
  std::string text = ss.str();
  std::map<std::string, int> count;
  std::regex re(R"RE(<[a-zA-Z][^>]*\sid="([^"]+)")RE");
  for( std::sregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it ) count[(*it)[1]]++;
  int failed = 0;
  for( auto &kv : count ) {
    if( kv.second > 1 ) { std::cout << "FAIL duplicate id: " << kv.first << " (" << kv.second << "x)\n"; failed++; }
  }
  if( count.empty() ) { std::cout << "FAIL no ids found\n"; failed++; }
  if( failed == 0 ) std::cout << "OK " << count.size() << " ids\n";
  return failed ? 1 : 0;
}
