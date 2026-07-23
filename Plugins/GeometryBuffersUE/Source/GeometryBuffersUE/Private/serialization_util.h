#pragma once

#include <stdint.h>
#include <string.h>


struct simple_buffer
{
	uint8_t* initial_ptr = nullptr;
	uint8_t* cur_ptr = nullptr;

	void initialize(void* buffer_pointer)
	{
		initial_ptr = (uint8_t*)buffer_pointer;
		cur_ptr = initial_ptr;
	}

	void write_buffer(const void* buffer, size_t num_bytes)
	{
		memcpy_s(cur_ptr, num_bytes, buffer, num_bytes);
		cur_ptr += num_bytes;
	}

	template<typename T>
	void write_element(T element)
	{
		write_buffer((void*)&element, sizeof(T));
	}


	void* get_pointer()
	{
		return (void*)cur_ptr;
	}

	void read_bytes(size_t num_bytes, void* buffer)
	{
		memcpy_s(buffer, num_bytes, cur_ptr, num_bytes);
		cur_ptr += num_bytes;
	}

	void* skip_bytes(size_t num_bytes)
	{
		void* tmp = cur_ptr;
		cur_ptr += num_bytes;
		return tmp;
	}

	template<typename T>
	void read_element(T& element)
	{
		read_bytes(sizeof(T), (void*)&element);
	}

};