# this is my implementation of suckerpinch (tom 7)'s network harder drives  

currently, it fragments the data into little pieces and sends them into countless internet hosts and then expects them to return the same fragment of data, and if they dont, the file is permanently ruined.  

you can use a predefined hosts at data/host2.txt which have atleast 50 loopback adresses but yknow, it wouldn't be fun if you cant see live data being destroyed! 

# usage
just run `bash run.sh` it'll compile the project and run the executable at build/ohio.o  