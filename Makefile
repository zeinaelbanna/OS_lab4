all: producer consumer

producer: producer.cpp
	g++ -std=c++17 -Wall -Wextra producer.cpp -o producer -pthread -lrt

consumer: consumer.cpp
	g++ -std=c++17 -Wall -Wextra consumer.cpp -o consumer -pthread -lrt

clean:
	rm -f producer consumer
