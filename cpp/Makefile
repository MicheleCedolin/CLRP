CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -ffp-contract=off -Wall -Wextra
all: stageA_test clrp_run clrp_report fastls_test fastrepair_test
stageA_test: stageA_test.cpp clrp.hpp
	$(CXX) $(CXXFLAGS) -o $@ stageA_test.cpp
fastls_test: fastls_test.cpp clrp.hpp
	$(CXX) $(CXXFLAGS) -o $@ fastls_test.cpp
fastrepair_test: fastrepair_test.cpp clrp.hpp clrp_heur.hpp
	$(CXX) $(CXXFLAGS) -o $@ fastrepair_test.cpp
clrp_run: clrp_run.cpp clrp.hpp clrp_heur.hpp clrp_depot.hpp clrp_layers.hpp
	$(CXX) $(CXXFLAGS) -o $@ clrp_run.cpp
clrp_report: clrp_report.cpp
	$(CXX) $(CXXFLAGS) -o $@ clrp_report.cpp
clean:
	rm -f stageA_test clrp_run clrp_report fastls_test fastrepair_test
