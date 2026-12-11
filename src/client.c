
#include <stdio.h>			
#include <string.h>			
#include <sys/socket.h>		//socket
#include <arpa/inet.h>		//inet_addr
#include <unistd.h>
#define MSG_LEN 1024


int main(int argc , char *argv[])
{
	int sock;
	int n;
	struct sockaddr_in adresse_server;
	char buff[MSG_LEN];
	
	//Create socket 
	sock = socket(AF_INET , SOCK_STREAM , 0);
	if (sock == -1)
		{
		printf("Could not create socket");
	}
	puts("Socket created");
	
	
	memset(&adresse_server, 0, sizeof(adresse_server));
	adresse_server.sin_family = AF_INET;
	adresse_server.sin_addr.s_addr = inet_addr("127.0.0.1");
		//adresse_server.sin_addr.s_addr = htonl(INADDR_ANY);
		//inet_aton("127.0.0.1", &adresse_server.sin_addr);
	adresse_server.sin_port = htons( 8888 );



	//Connect to remote server //////////////////////////////////////////////////////
	if (connect(sock , (struct sockaddr *)&adresse_server , sizeof(adresse_server)) < 0)
		{
		perror("connect failed. Error");
		return 1;
	}
	puts("Connected\n");
	
	
	while (1) {
			// Cleaning memory
		memset(buff, 0, MSG_LEN);
		
			// Getting message from client
		printf("Message: ");
		
		fgets(buff, sizeof(buff), stdin);
			// Sending message (ECHO)
		if (send(sock, buff, strlen(buff), 0) <= 0) {
			printf("Send failed");
			break;
		}
		printf("Message sent!\n");
		
			// Cleaning memory
		memset(buff, 0, MSG_LEN);
		
			// Receiving message
		if (recv(sock, buff, MSG_LEN, 0) <= 0) {
			printf("Recv failed \n");
			break;
		}
		printf("Server reply : %s", buff);
	}
	
		close(sock);
	return 0;
}