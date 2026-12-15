# Where Ipopt is: PAPERBOAT_IPOPT_INCLUDE_DIR and PAPERBOAT_IPOPT_LIBRARY, NOTFOUND when it isn't installed. Its headers
# are in include/coin-or from Ipopt 3.14's own install (Homebrew's, #20), include/coin in Ubuntu's coinor-libipopt-dev.
find_path(PAPERBOAT_IPOPT_INCLUDE_DIR IpIpoptApplication.hpp PATH_SUFFIXES coin-or coin)
find_library(PAPERBOAT_IPOPT_LIBRARY ipopt)
