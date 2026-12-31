import { native } from 'rcx'

export interface HttpResponse {
  status: number
  body: string
}

export interface HttpSpec {
  post(url: string, body: string): Promise<HttpResponse>
}

export default native<HttpSpec>('Http')
