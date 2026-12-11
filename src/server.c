#include<stdio.h>
#include<string.h>		//strlen
#include<sys/socket.h>	//socket
#include<arpa/inet.h>	//inet_addr
#include<unistd.h>		//write
#define MSG_LEN 1024


int main(int argc , char *argv[])
{
	int socket_desc , client_sock ;
	struct sockaddr_in server , client;
	
	char buff[MSG_LEN];
	
	//Create socket
	socket_desc = socket(AF_INET , SOCK_STREAM , 0);	//AF_INET IPv4, SOCK_STREAM TCP
	if (socket_desc == -1)
		{
			printf("Could not create socket");
	}
	puts("Socket created");
	
	
	
	//Prepare the sockaddr_in structure
	memset(&server, 0, sizeof(server));
	server.sin_family = AF_INET;
	server.sin_addr.s_addr = htonl(INADDR_ANY);
		//adresse_server.sin_addr.s_addr = inet_addr("127.0.0.1");
		//inet_aton("127.0.0.1", &adresse_server.sin_addr);
	server.sin_port = htons( 8888 );
	
	//Bind
	if( bind(socket_desc,(struct sockaddr *)&server , sizeof(server)) < 0)
		{
		//print the error message
		perror("bind failed. Error");
		return 1;
	}
	puts("bind done");
	
	//Listen
	listen(socket_desc , 3);
	
	//Accept and incoming connection 	
	puts("Waiting for incoming connections...");
	socklen_t len = sizeof(client);
	
	
	//accept connection from an incoming client
	client_sock = accept(socket_desc, (struct sockaddr *)&client, &len);
	
	if (client_sock < 0)
		{
		perror("accept failed");
		return 1;
	}
	puts("Connection accepted");
	
	
	

	while (1) 
	{
		// Cleaning memory
		memset(buff, 0, MSG_LEN);
		
		// Receiving message
		if (recv(client_sock, buff, MSG_LEN, 0) <= 0) {
			puts("Client disconnected");
			break;
		}
		printf("Received: %s", buff);
		// Sending message (ECHO)
		if (send(client_sock, buff, strlen(buff), 0) <= 0) {
			break;
		}
		printf("Server reply:!\n");
	}	
	
	
			
close(socket_desc);
	
	return 0;
}